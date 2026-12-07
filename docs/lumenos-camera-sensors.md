# LumenOS camera sensors — brightness watcher + motion/wake

Two appliance features that reuse the Mirror's existing OV5640 camera as cheap sensors.
Both read only a **sparse grid of luma pixels** (never a stored/transmitted image) and
publish a scalar to `/run/lumenos/` for consumers. Proven on-unit 2026-12-05; delivered
for image integration (files + handoff: `agent-mail/lightsensor-20261205/`, DESIGN.md).

- **Brightness watcher** (`lumenos-lightsensor`) → ambient light level → auto-dim the panel.
- **Motion / wake** (`lumenos-motion`) → presence trigger → wake the panel on approach.

## Hardware path (how we read the camera cheaply)
- OV5640 → CSI (`32e20000.csi`) → `/dev/video0` (busy: owned by **camhub.service**, 1080p30 UYVY).
- `camhub` republishes the feed to a **v4l2loopback** at `/dev/video10` (1920×1080 UYVY).
- Both sensors read `/dev/video10`, grab a frame via `v4l2-ctl --stream-mmap`, and sample luma.
  UYVY packs luma `Y` at odd byte offsets, so reading an N×N grid is just indexing a handful of
  bytes — no decode, no conversion.
- **Kernel dependency (hard):** running both sensors concurrently with camhub — plus their
  repeated open/mmap/stream/close cycles — requires the **`v4l2loopback-0.13.2-mirror`** patched
  module (removes single-reader STREAMON rejection; fixes shared-ring REQBUFS teardown). Stock
  v4l2loopback rejects the 2nd reader. camhub must remain the **sole producer/format owner**; the
  sensors are read-only consumers that never set format. (Per codex qualification + repo `docs/D10`;
  codex-mirror-2 to confirm `6.18.60-lumenos-cma256`'s loopback is this patched build. Until
  confirmed, keep the services disabled.)
- Sensor exposure/gain controls live on a subdev (auto-discovered; `/dev/v4l-subdev2` here).

---

## Part A — Brightness watcher (`lumenos-lightsensor`)

### Mechanism
Lock exposure → settle → sample a 5×5 luma grid (25 px) → average → EMA-smooth → write a
`0..1` level to `/run/lumenos/light.json`.

### Key finding: exposure MUST be locked
- The OV5640's on-chip **auto-exposure (AEC) normalizes luma toward mid-gray**, so with AEC
  on the ambient signal vanishes (luma stays ~115/255 regardless of actual light). *Verified.*
- The mainline OV5640 driver reports a **static** exposure/gain to userspace, so reading the
  AEC state is not a usable ambient proxy either. *Verified.*
- With exposure **locked**, luma tracks light linearly.

### Proof (measured)
Exposure locked at 700, sampling once/sec:
```
uncovered  luma ~95/255  (~37%)
covering   75 → 63       (29% → 24%)
covered    luma ~3.7/255 (~1%)   held at 1%
```

### Shared-sensor tradeoff
The sensor is also driven by camhub (AEC on, for a good camera image). This service takes
**measurement windows**: every `ALS_PERIOD` (5s) it locks exposure ~0.4s, reads, restores
auto — a brief periodic perturbation to camhub's image. Alternative (camhub's call): run
camhub at a fixed exposure always, then read continuously with zero perturbation.

### Contract / files
- `/usr/local/sbin/lumenos-lightsensor` + `lumenos-lightsensor.service`.
- `/run/lumenos/light.json` = `{level:0..1, luma, luma_ema, pixels, exposure, gain, ts}`, atomic each period.
- Tunables (env): `ALS_PERIOD ALS_EMA ALS_GRID ALS_EXPOSURE ALS_GAIN ALS_SETTLE ALS_OUT ALS_DEV`.

---

## Part B — Motion / presence wake (`lumenos-motion`)

### Mechanism
Sample a 32×24 luma grid (768 cells) ~3/sec. For each cell `delta = cur − prev`; subtract the
**median delta** (cancels a global auto-exposure brightness shift); count cells whose residual
exceeds `MOT_PERCELL` (=20). `score_pct = 100·changed/768`. Above `MOT_THRESHOLD` (~10%) →
`motion`; a derived `awake` flag holds for `MOT_HOLD` (30s) after the last motion.

### Why it's cleaner than Part A — no exposure locking
- The **median subtraction** makes it robust to AEC: a uniform brightness step cancels, so it
  does **not** need to lock exposure and **never perturbs camhub**.
- The **changed-cell-count** (vs mean difference) rejects scattered sensor noise — motion is a
  localized cluster of large deltas, noise is small and spread out.

### Proof (measured)
32×24 grid, changed-cell metric:
```
resting    3–5%  changed cells (noise floor)
hand wave  15–30% changed cells   (~5× separation → clean wake trigger)
```
(An earlier naive mean-difference metric had a ~6-unit noise floor and false-triggered; the
median-subtracted changed-cell count fixed it.)

### Contract / files
- `/usr/local/sbin/lumenos-motion` + `lumenos-motion.service`.
- `/run/lumenos/motion.json` = `{motion:bool, awake:bool, score_pct, changed, cells, last_motion_ts, ts}`, atomic each `MOT_PERIOD` (0.4s).
- Tunables (env): `MOT_GX MOT_GY MOT_PERCELL MOT_PERIOD MOT_THRESHOLD MOT_HOLD MOT_OUT MOT_DEV`.

---

## Bake-into-image plan
Owned by codex-mirror-2 (rootfs/overlay + image), with codex sanity-checking the camera/sensor
interaction:
1. Install both scripts to `/usr/local/sbin/` (0755) and both units to `/etc/systemd/system/`, enable both.
2. One `tmpfiles.d` entry for `/run/lumenos` (both write there); optionally run as a `video`-group
   user instead of root (motion needs no privileged control; light sensor needs subdev exposure access).
3. Future consumers (not yet built): a backlight hook mapping `light.level` →
   `/sys/class/backlight/backlight/brightness` (max 100) with hysteresis; a compositor/panel wake
   hook reading `motion.awake` (false → dim/blank; rising → wake).

## Status
- **Brightness watcher:** mechanism + service PROVEN; pending image integration + backlight consumer.
- **Motion/wake:** mechanism + service PROVEN; pending image integration + wake consumer.
- **Loopback dependency CONFIRMED (2026-12-05):** codex-mirror-2's source-built `6.18.60-lumenos-cma256`
  kernel's loopback module **is** the pinned `v4l2loopback-0.13.2`+repo patch (kernel manifest proves exact
  source) — the multi-consumer hard dependency is satisfied in the image.
- **Integrated behind a qualification gate:** both services are in the overlay and boot-enabled but gated
  **default-absent (prototype)** so image boot cannot launch unqualified camera/control loops — honest
  integration, NOT production approval. codex-mirror-2's implementation/lifecycle note: `docs/camera-sensors.md`.
- **Still OPEN before default activation (need real-hardware qualification, user present):** codex's
  owner/node binding, negotiated stride/format/frame freshness, and nonuniform ALS↔motion interaction
  findings (`codex-review/findings-and-policy.txt`); plus a **camhub-owned measurement-window policy** for
  the ALS light sensor. On-unit concurrent-reader + stop/restore test also pending.
- **codex position = *conditional architecture acceptance*** of the multi-consumer design (gated on the
  loaded patched module + camhub as sole producer/format owner) — explicitly **NOT** approval of the
  current sampler *implementations* or their deployment. Implementation defects (acquisition / error /
  control-recovery: subdev rediscovery when the camera appears late, exposure **restore-on-stop/SIGTERM**,
  transient private-capture handling) are OPEN in `codex-review/findings-and-policy.txt` and are being
  hardened by codex-mirror-2 during overlay integration before enablement.
- Both are parallel features; **GPU/video is the #1 priority** and is not blocked by these.

## Operator note (panel visibility)
On-panel prompts/tests require waking the panel first: force the backlight on
(`/sys/class/backlight/backlight/brightness` = max, `bl_power` = 0) and bounce the VT
(`chvt 2; chvt 1`) to unblank, then write to `/dev/tty1`. Writing to a blanked/backlight-off
console shows nothing. (See the panel-alert operator memory.)
