# LumenOS hand-gesture control — design & architecture

**Status:** RESEARCH + DESIGN ONLY. Nothing in this document has been run on, flashed to, or
SSH'd into the Mirror. All performance figures for the target SoC are *estimates* derived from
cited third-party benchmarks and clearly labelled as such; every one carries an on-device
qualification task in §6. Do not treat any number here as measured on this hardware.

**Scope:** how hand-gesture control works on the LumenOS smart mirror, which has **no touchscreen**
(confirmed: a full I²C scan finds no touch controller — see `hardware-reference.md`). Gestures are
the *only* mid-air input besides the single SNVS power button (`KEY_PROG1`).

**Audience:** implementers of a future `lumenos-gesture` service and the `lumenos-ui` Qt/QML app.

---

## 0. TL;DR recommendation

Build gesture control as a **tiered classic-CV-first pipeline**, not as an always-on neural
network. Concretely:

- **Tier 0 — always-on classic CV (recommended as the shipping path).** Extend the proven
  `lumenos-motion` sparse-luma-grid prototype into a `lumenos-gesture` service that does
  presence/wake *and* directional swipe (L/R) by tracking the **centroid of changed cells** over
  a short window. This delivers the headline product gesture — open-hand swipe to change scene —
  at **< 5 % of one A53 core** and ~150–250 ms end-to-end latency, with no ML and no NPU. It
  reuses the existing median-subtraction AEC-cancellation trick that is already qualified on-unit.
- **Tier 1 — on-demand lightweight ML (optional, future, gated).** Only when the user *engages*
  (sustained centred presence) do we spin up a TFLite palm/landmark model (MediaPipe-Hands class)
  via **XNNPACK on NEON**, ROI-cropped and down-res'd, at a low frame rate, to confirm an open
  palm and enable finer control (dwell-select / push). It early-exits the instant motion stops.
  Our estimate is this costs a short **~0.7–1.3 core-second burst** per engagement and runs at
  ~6–12 fps — acceptable only because it is *not* continuous.

Rationale: the GC600 GPU is **GLES 2.0 only** (no OpenCL/compute/Vulkan), so every TFLite GPU/
OpenCL delegate is unavailable and all ML is CPU-bound on 4× Cortex-A53 that are *already* shared
with camhub, Weston, the Qt UI and GPU-composited ambient video. A continuous hand-landmark model
would plausibly consume 0.8–1.5 cores on its own (§2b), which this box cannot spare. Classic CV
covers the product's actual requirement (swipe-to-change-scene + wake) for almost free; ML is a
luxury reserved for an explicit engage window.

---

## 1. Gesture vocabulary

The room context is a wall/console mirror viewed at ~0.5–1.5 m in a home (bedroom/bathroom/
hallway). Gestures must be *discoverable*, *hard to trigger by accident*, and *cheap to detect*.
Minimal set:

| # | Gesture | Meaning | Detector tier | Why it earns its place |
|---|---------|---------|---------------|------------------------|
| G0 | **Presence / approach** | wake panel from dim/blank | Tier 0 (already built) | Zero-effort; the mirror should light up as you walk up. Already proven (`lumenos-motion`). |
| G1 | **Open-hand swipe LEFT** | next scene | Tier 0 | The headline product gesture (design kit). Maps to Day→Sunset→Night. |
| G2 | **Open-hand swipe RIGHT** | previous scene | Tier 0 | Inverse of G1. |
| G3 | **Palm-hold engage** | "I'm about to control you" — arms finer gestures, shows an on-screen affordance | Tier 0 coarse → Tier 1 confirm | Prevents accidental triggers; gates the expensive ML. A held, centred, low-motion blob is cheap to detect; ML (if present) confirms it is genuinely an open palm. |
| G4 | **Dwell-select** (optional) | activate the focused widget by holding the hand still over it for ~1 s | Tier 1 (or Tier 0 coarse) | No-NPU-friendly selection primitive; dwell needs only positional stability, not fine landmarks. |
| G5 | **Push / shove** (optional, later) | confirm / "enter" | Tier 1 | Z-motion (apparent hand *growth* in frame) is detectable without depth; kept optional because it is the least reliable monocularly. |

Deliberately **excluded**: multi-finger counts, pinch, OK-sign, two-handed gestures. They demand
full 21-landmark tracking every frame (continuous Tier-1), which the CPU budget forbids, and they
are poor at mirror viewing distance with a wide-angle lens. If the product later wants them, that
is a hardware conversation (§7).

**Engage model (anti-false-trigger).** Mirror the design-kit mockup's state machine (it is already
tuned and is the product's reference behaviour — see
`/fast-pool/projects/lumenos-ui/design/design-kit/LumenOS-demo.html`, `swipe()`):

- A swipe only fires while *engaged* (an open hand is present).
- One swipe per hand-raise: after firing, **lock** until the hand is lowered. The mockup resets
  `locked` only after the hand is absent for **240 ms**.
- Swipe geometry (mockup, canonical): origin = middle-finger MCP (landmark 9), coordinates
  **mirrored in X** (selfie view: `x → 1−x`). Origin resets if older than **650 ms** or if the
  hand moves **> 0.12 of frame height** vertically (rejects diagonal/noise). Fire when horizontal
  travel **|Δx| ≥ 0.18 of frame width** within the 650 ms window; sign of Δx picks direction.
- Tier 0 reproduces these *thresholds* against the changed-cell **centroid** instead of landmark 9
  (see §2a). The 0.18-width / 650 ms / one-shot-lock semantics carry over unchanged so behaviour
  matches the mockup whether a swipe was classified by CV or ML.

---

## 2. Candidate approaches vs the CPU/GPU budget

Budget baseline (from `hardware-reference.md`): SoC NXP i.MX8M Mini, **4× Cortex-A53 @ ~1.6–1.8
GHz**, no NPU; GPU Vivante **GC600 / etnaviv / GLES 2.0 only** (no OpenCL, no GLES3.1 compute, no
Vulkan); VPU Hantro G1/G2 = **decode only**. Already resident and consuming the box: `camhub`
(1080p30 UYVY → v4l2loopback `/dev/video10`), the Weston GL compositor, the `lumenos-ui` Qt/QML
app, and (target) GPU-composited ambient video decode. Realistic **free budget for gesture is
roughly 1 to 1.5 A53 cores steady-state**, and GPU headroom is essentially zero for compute
(it's doing composition + video).

### 2a. Pure classic CV — extend the sparse-grid prototype

The existing `lumenos-motion`
(`/fast-pool/projects/lumenos/rootfs/overlay/usr/local/sbin/lumenos-motion`) samples a 32×24 luma
grid from `/dev/video10`, subtracts the **median per-cell delta** (cancels global AEC brightness
shift — see `lumenos-camera-sensors.md`), and counts cells changed above a per-cell threshold.
Measured on-unit: hand-wave = 15–30 % changed cells vs 3–5 % resting floor (~5× separation).

**What we add for *direction* (swipe L/R):**

1. **Changed-cell centroid.** For each frame, compute the (x,y) centroid of the set of cells whose
   median-subtracted delta exceeds threshold. A moving hand produces a localized cluster; its
   centroid is a cheap proxy for hand position. Cost: one pass over the grid — a few hundred to a
   few thousand integer ops.
2. **Centroid trajectory + swipe test.** Keep a short ring buffer (≈ 650 ms) of centroids with
   monotonic timestamps. Apply the mockup's logic to the centroid-x: reset origin if stale or if
   vertical travel is large; fire when horizontal travel exceeds 0.18 of frame width with coherent
   direction (monotone sign, low vertical variance). This is the *same* state machine as the
   mockup, fed by a CV centroid instead of an ML landmark.
3. **Optional sparse optical flow** (Lucas–Kanade on ~20–40 tracked points, or simple block
   matching on the grid) to get a signed horizontal flow vector as a second direction cue, used to
   disambiguate when the changed-cell cluster is diffuse. Only worth it if §6 shows the centroid
   alone has too many wrong-direction errors; LK on tens of points at ~15 fps is still cheap
   (single-digit % of a core in C).

**Reliably does:** presence/wake (G0, already proven); a deliberate, roughly-horizontal
open-hand sweep across the mirror → L/R direction (G1/G2); palm-hold-ish *engage* as "a persistent,
centred, low-motion blob" (coarse G3); dwell as "centroid stationary within a tolerance for N ms"
(G4). These are exactly the shipping gestures.

**Cannot reliably do:** tell an *open palm* from a fist, a forearm, a passing pet, or a waved
phone — it has **no pose/shape model**, only "where did luma change and which way is it moving."
It is fooled by: two things moving at once, a reflection/second person, strong non-uniform lighting
changes (the ALS exposure windows — see §7), and swipes that are too slow (fall below the 0.18/
650 ms velocity gate) or too diagonal. These are mitigated by the engage gate + one-shot lock +
velocity/coherence thresholds, not eliminated.

**Cost (estimate):** The current prototype samples via a `v4l2-ctl --stream-mmap` **subprocess per
sample** at 0.4 s intervals — fine for wake, but subprocess spawn + full-frame file write is
wasteful and too slow for swipe tracking. For gesture we need **~12–15 fps** and a persistent
reader. A persistent mmap reader + a 48×36 (1728-cell) grid + centroid + trajectory in **C/C++**
is estimated at **< 5 % of one A53 core**; even in Python with a persistent `v4l2` mmap (no
per-frame subprocess) it should stay in the low single-digit %. The dominant cost is the memory
touch of indexing luma bytes out of a 4 MB UYVY frame at 15 fps (~60 MB/s of strided reads), not
arithmetic. **This is the cheapest option by a wide margin and covers the product requirement.**

### 2b. Lightweight ML on CPU — MediaPipe-Hands / TFLite via XNNPACK on NEON

MediaPipe Hands is a two-stage pipeline: a **palm detector** (BlazePalm, SSD-like, square anchors)
that finds an oriented hand box, then a **hand-landmark model** that regresses 21 2.5D landmarks +
a hand-presence flag. In steady tracking the palm detector runs *rarely* (only when the landmark
model loses the hand); per frame you normally pay only the **landmark model**. This is the model
the design kit's web mockup uses (`hand_landmarker.task`, float16, `numHands:1`).

**Published reference numbers (NOT this SoC):**

- MediaPipe Hands paper, Table 3 (per-model latency, flagship phones): **Light** 1.0 M params —
  6.6 ms (Pixel 3), 5.6 ms (S20), 1.1 ms (iPhone 11); **Full** 1.98 M params — 16.1 ms / 11.1 ms /
  5.3 ms; **Heavy** 4.02 M params — 36.9 ms / 25.8 ms / 7.5 ms. [1]
- Google's current Hand Landmarker guide: full bundle **17.12 ms CPU / 12.27 ms GPU on a Pixel 6**.
  [2]
- Qualcomm AI Hub model card: palm detector **1.76 M params / 6.75 MB** float; landmark detector
  **2.01 M params / 7.70 MB** float. [3]

**Why those don't transfer, and how we scale them to A53:** Pixel 3/6 CPU figures are on
**out-of-order "big" cores (A75/A76-class @ ~2.6–2.8 GHz)**. The i.MX8MM has only **in-order
dual-issue A53 @ ~1.7 GHz**. For NN GEMM/conv workloads, A53 is roughly **2–2.5× slower per clock**
than an A75-class core, and the clock is ~1.6× lower → **~3.3–4× slower per core**. An embedded
write-up citing MediaPipe on an embedded ARM A53 reports roughly **3× slower than a modern laptop
and ~20× slower than a workstation** (no absolute ms), consistent with this. [4] An independent
anchor: TFLite+XNNPACK multi-threaded on a **Raspberry Pi 3B+ (quad A53 @ 1.4 GHz)** runs
MobileNet-class nets in the **tens-to-~120 ms** range (reported ~82 ms for a MobileNetV2-class net,
~122 ms for MobileNetV1; parse uncertain). [5] XNNPACK ships hand-tuned A53 assembly microkernels,
and int8 quantization gives roughly a **further ~2× speedup** over float on these cores. [6][7]

**Resulting estimates for this box (float32, XNNPACK/NEON):**

| Model (full-res) | Big-core ref | Est. 1× A53 @1.7 GHz | Est. 2–3 threads | int8, 2–3 threads |
|---|---|---|---|---|
| Palm detector (Light-class) | ~6.6 ms | **~25–30 ms** | ~12–18 ms | ~7–10 ms |
| Hand-landmark **Full** | ~16 ms | **~55–65 ms** | ~25–40 ms | ~15–25 ms |
| Back-to-back detect+track frame | — | **~80–95 ms** | ~40–55 ms | ~22–35 ms |

So **continuous** full-pipeline tracking is ~**8–12 fps best case** and consumes on the order of
**0.8–1.5 cores** when it has to share only 1–1.5 free cores — i.e. it would starve the compositor/
video and likely thermally throttle the A53s. **Palm-detection-only** (just "is a hand present,
where, oriented how") is ~2× cheaper than full landmarks and could gate things, but it still can't
read swipe *motion* on its own — you need either temporal tracking of the box centroid (which is
what Tier 0 already does more cheaply) or the landmark model.

**Cost difference, palm-only vs full 21-landmark:** palm detector alone ≈ **~25–30 ms/frame/core**
(float) and tells you presence + a bounding box + rotation; it does **not** give finger pose, so it
cannot by itself say "open palm" vs "fist" reliably, nor track a fingertip. Full 21-landmark adds
the ~55–65 ms landmark pass and *does* give open-vs-closed (the mockup's four-extended-fingers test
on tips 8/12/16/20) and a precise point to track. Practically: palm-only is enough to **confirm
engage** (a hand is there, centred); full landmarks are only needed for pose-gated select/push.

**Mitigations that make ML tolerable (all applied in Tier 1):** run inference only inside an engage
window; feed a **down-res'd ROI** (crop to the motion centroid, scale to ~128–192 px) not the full
1080p; cap to **~5–8 fps** (every Nth frame); pin to ≤ 2 threads so the compositor keeps a core;
**early-exit** the instant Tier-0 motion drops to the resting floor; prefer an **int8-quantized**
model. Even so, treat all numbers above as *estimates to be measured* (§6).

### 2c. Hybrid / tiered (the recommended shape)

Cheap CV **always on** for wake + coarse swipe; the ML model is **invoked only when a hand is
present / only in an engage window**, at reduced resolution and frame rate. This is the natural
fit because:

- Tier 0 already gives us the two things the product demands (wake + swipe L/R) for ~free.
- Tier 0's changed-cell centroid is a *perfect trigger and ROI provider* for Tier 1: it says
  "something hand-sized is moving here," which both gates the expensive model and crops its input.
- Tier 1 runs in short bursts (an engage window), so its ~0.8–1.5-core cost is amortised to near
  zero at idle and only spikes while the user is deliberately interacting — exactly when the
  ambient-video load is least important and a brief composition hiccup is acceptable.

### 2d. Other pragmatic options

- **Tiny custom gesture classifier.** Instead of MediaPipe, train a *small* bespoke net (e.g. a
  tiny CNN on a 32×32 or 48×48 grayscale ROI, int8) to output {no-hand, open-palm, fist, other} —
  pose classification only, no landmark regression. Estimated single-digit-ms on A53 and far
  cheaper than MediaPipe landmarks. This is the *right* Tier-1 upgrade if §6 shows classic CV
  can't reliably gate engage: we don't need 21 landmarks, we need "is this an open palm." Flagged
  as a design option; it needs a training-data effort we don't have yet.
- **Temporal 3-frame "gesture-as-trajectory" classifier.** Feed 3 downsampled frames (or the
  centroid trajectory + flow features) into a tiny MLP to classify swipe-L / swipe-R / none. Also
  cheap; essentially a learned version of the Tier-0 heuristic. Optional hardening path.
- **Would-need-hardware-we-don't-have:** robust gestures *in the dark* (night scene, lights off)
  and reliable z-depth (push/pull, hover distance) really want a **ToF or IR sensor + IR
  illuminator**. The OV5640 is visible-light only with on-chip AEC; in a genuinely dark room there
  is no luma signal to work with and *no* CV or ML approach on this camera will see a hand. This is
  a hardware limitation to state plainly, not a software problem to solve (see §7). A cheap
  I²C/GPIO PIR or a VL53L1X ToF could add dark-room presence/approach, but that is a BOM change.

---

## 3. Recommendation ("high performance, no NPU")

**Ship Tier 0 (classic CV) as the gesture system. Design Tier 1 (on-demand ML) as an optional,
separately-qualified enhancement, off by default behind a prototype marker like the existing
sensors.**

Concrete targets:

| Parameter | Tier 0 (ship) | Tier 1 (optional, engage-only) |
|---|---|---|
| Input to pipeline | 48×36 luma grid sampled from 1080p UYVY (no decode) | ROI crop around centroid, scaled to **128×128 or 192×192** |
| Processing frame rate | **12–15 fps** | **5–8 fps** (every Nth frame), early-exit on no-motion |
| Target end-to-end latency (gesture complete → event emitted) | **≤ 250 ms** (swipe is a 650 ms window; detection adds ~1–2 frames) | **≤ 300 ms** for an engage/select confirmation |
| Expected CPU load | **< 5 % of one A53 core** steady-state (C/C++); low single-digit % in Python w/ persistent mmap | burst **~0.8–1.3 cores for a few seconds** per engagement; ≈ 0 at idle |
| Memory | a few MB (grid buffers + ring) | + **~8–15 MB** model + arena (int8 model ~2–4 MB) |
| GPU use | none | none (GLES2-only box; CPU/XNNPACK only) |
| Thread pinning | 1 thread | ≤ 2 threads, leave ≥ 2 cores for compositor+video |

**Must be measured on-device before trusting (see §6):** per-frame CPU% and RSS of the service;
end-to-end swipe latency; swipe recognition rate and *wrong-direction* rate; idle false-trigger
rate over hours; impact on **camhub fps** and on **compositor frame pacing / video smoothness**
when the pipeline runs; A53 **thermal/throttle** behaviour under a sustained Tier-1 burst; and, if
Tier 1 is built, the *real* palm/landmark inference ms with `benchmark_model --use_xnnpack=true`.

Why not continuous ML: it is the only option that *can't* be made to fit — a continuous landmark
model is estimated at ~0.8–1.5 cores on a box with ~1–1.5 free, so it would fight the compositor
and video decode and risk thermal throttling, for a capability (open-palm swipe) that Tier 0
already delivers. "High performance, no NPU" on this SoC **means** classic CV first.

---

## 4. Architecture & integration

### 4.1 The `lumenos-gesture` service

A single long-lived service that reads `/dev/video10` **read-only** and emits gesture **events**.
It **subsumes `lumenos-motion`** (motion/wake is the first stage of the same grid pipeline), so we
do **not** add a new loopback reader — we replace the motion service with a superset. After this
lands, the concurrent readers of `/dev/video10` are: **camhub (sole producer/format owner)** +
**`lumenos-gesture` (reader, includes wake)** + **`lumenos-lightsensor` (reader, exposure
windows)** — two readers, one producer.

Pipeline (single process, staged, early-exit):

```
/dev/video10 (UYVY 1080p30, persistent mmap, READ-ONLY, never sets format)
      │  grab latest frame (freshness-checked; see §4.4)
      ▼
[S1] sparse luma sample  → 48×36 grid (strided byte reads, no decode)
      ▼
[S2] median-subtract Δ, count changed cells   → score_pct   → PRESENCE / WAKE (G0)
      │  if score_pct < resting floor for T → publish awake=false, SLEEP (early-exit)
      ▼
[S3] changed-cell CENTROID + trajectory ring (~650 ms)
      ▼
[S4] engage state machine (open-ish blob, centred, held)  → ENGAGE (G3 coarse)
      ▼
[S5] swipe test (mockup semantics: |Δx|≥0.18w, <650ms, |Δy|<0.12h, one-shot lock)
      │                                           → SWIPE L/R (G1/G2), DWELL (G4)
      ▼ (OPTIONAL, only while engaged, only if Tier-1 enabled)
[S6] ROI crop → scale 128–192px → int8 TFLite (XNNPACK, ≤2 thr) → palm/landmark
      │                                           → pose-confirmed ENGAGE / SELECT / PUSH
      ▼
[OUT] emit event on socket + update latest-state file  (§4.3)
```

Implementation language: **C or C++** for the shipping Tier-0 path (persistent V4L2 mmap +
tight per-frame loop at 15 fps — Python with per-frame subprocess is explicitly *not* adequate
here, though a persistent-mmap Python build could do Tier 0 if preferred for consistency with the
existing sensor scripts; benchmark both in §6). Tier 1 links `libtensorflowlite` + XNNPACK.

Runs unprivileged in the `video` group (needs only read access to the loopback; unlike the light
sensor it **never** touches subdev exposure/gain controls — this keeps it AEC-neutral like
`lumenos-motion` today). systemd unit modelled on `lumenos-motion.service`, gated **default-absent
behind a prototype marker** (e.g. `/etc/lumenos/sensors/enable-gesture-prototype`) exactly as the
current camera services are, so an image boot never launches an unqualified control loop.

### 4.2 IPC to `lumenos-ui` — decision

The existing house style is **scalar JSON publishers in `/run/lumenos/`** polled by consumers
(`light.json`, `motion.json`). That is correct for *continuous scalars* (brightness, awake-flag)
but **wrong for discrete events**: a swipe is a one-shot edge, and a polled file loses transients
(two swipes between polls collapse to one; the consumer must do its own edge-detection/debounce and
can miss events). We therefore use a **hybrid**:

| Option | Verdict |
|---|---|
| **Unix-domain socket** (`SOCK_SEQPACKET` or datagram), line-delimited JSON events | **CHOSEN for events.** Push, no polling, no missed edges, message boundaries preserved. Qt has `QLocalSocket` natively — a clean fit for the QML app. One or few local consumers, zero extra daemons. |
| **`/run/lumenos/gesture.json` latest-state file** (atomic rename) + inotify | **CHOSEN as a companion**, for presence/awake/engage *state* (level-triggered), late-joiners, and debugging — consistent with `motion.json`/`light.json`. Not the primary channel for discrete swipes. |
| **D-Bus** | **Rejected.** Pulls in a bus daemon + marshalling for a single-appliance, one-to-few local link; heavier than `QLocalSocket` for no benefit here. |

So: **discrete gesture events → unix socket `/run/lumenos/gesture.sock`; continuous state →
`/run/lumenos/gesture.json`** (which also carries `awake`, superseding `motion.json`). `lumenos-ui`
opens the socket (auto-reconnect) and treats the JSON file as the fallback/boot-time snapshot.

### 4.3 Event schema

Socket messages (one JSON object per message / per line):

```json
{
  "v": 1,
  "type": "swipe",            // presence | engage | swipe | dwell | push | disengage
  "direction": "left",        // left | right | none   (swipe only)
  "confidence": 0.82,         // 0..1
  "source": "cv",             // cv | ml   (which tier classified it)
  "seq": 1473,                // monotonic event counter (consumer dedup / gap detection)
  "ts_mono": 81423.611,       // CLOCK_MONOTONIC seconds (for latency math)
  "ts_wall": 1765000000.12,   // wall clock (for logs; RTC may be wrong pre-NTP — see HW ref)
  "centroid": [0.63, 0.41],   // normalized frame coords of the hand blob (optional, debug/ROI)
  "roi": [0.4,0.2,0.3,0.5],   // normalized x,y,w,h of motion region (optional)
  "frame_age_ms": 38          // freshness of the source frame at classification time
}
```

Latest-state file `/run/lumenos/gesture.json` (level-triggered, atomic rename each tick):

```json
{
  "ok": true, "awake": true, "present": true, "engaged": false,
  "score_pct": 4.2, "centroid": [0.5,0.5], "last_event_seq": 1473,
  "tier1_active": false, "ts_mono": 81423.6, "ts": 1765000000.1
}
```

**UI mapping:** `swipe.left → next scene`, `swipe.right → previous scene` (Day/Sunset/Night),
honouring the 650 ms scene-fade already in the design kit; `engage` → show a control affordance;
`dwell`/`push` → activate the focused widget (future). The **one-shot lock** lives in the service,
so the UI just acts on each event; it should still debounce on `seq`.

### 4.4 Coexistence with camhub and the other consumers

- **camhub stays sole producer and format owner** of `/dev/video10`. `lumenos-gesture` opens it
  read-only, **never** calls `S_FMT` / sets format, and tolerates camhub restarts (reconnect loop).
  This is the same contract `lumenos-motion` already honours.
- **Hard kernel dependency carries over:** multiple concurrent readers with
  stream/REQBUFS teardown require the patched **`v4l2loopback-0.13.2-mirror`** module (removes the
  single-reader STREAMON rejection; fixes shared-ring REQBUFS teardown). This is confirmed present
  in the source-built `6.18.60-lumenos-cma256` kernel (`lumenos-camera-sensors.md`), but the
  reader stop/restart + producer-reconnect lifecycle cases are **still open** (codex findings) and
  must be re-checked for a *third* long-lived reader pattern (§7).
- **Frame freshness:** read the *latest* buffer, not a stale queued one (a swipe decided on a
  100 ms-old frame mis-times the velocity gate). Track buffer timestamps / drop to newest; publish
  `frame_age_ms` and reject frames older than a bound. (This is one of codex's open "frame
  freshness / negotiated stride" items — do not assume it's solved.)
- **ALS interaction:** `lumenos-lightsensor` briefly forces manual exposure/gain every ~5 s, a
  visible luma glitch. The median-subtraction already cancels *uniform* steps, but a non-uniform
  AEC transition can inject a false centroid shift → a **false swipe**. Mitigation: have the ALS
  service publish an "exposure-window-active" flag (or timestamp range) that `lumenos-gesture`
  reads to **blank/ignore** frames during and ~1 frame after each window. Coordinate via a small
  flag in `/run/lumenos/` (e.g. `als.json: {window_active, until_mono}`). Listed as an open item
  in §7; the existing docs already flag that median subtraction "does not guarantee immunity" to
  these transitions.

### 4.5 Camera-mounting / rotation caveat (must be resolved on-device)

The panel is a landscape LVDS glass **mounted 90° clockwise** in a portrait body; the UI renders
portrait and rotates 90° CCW (`hardware-reference.md`). The OV5640 almost certainly shares that
physical rotation, so the **sensor's native X axis is not the user's left↔right**. The mockup
mirrors X for a selfie view; our pipeline additionally has to map the *rotated* sensor axes to the
user's horizontal. **Make the swipe axis and sign configurable** (env, e.g. `GES_AXIS=x|y`,
`GES_FLIP_H`, `GES_FLIP_V`) and determine the correct mapping empirically with the user present —
do not hard-code it. This is a concrete open question (§7), not an assumption to bake in.

---

## 5. Performance-budget analysis

**Core accounting (estimate) on 4× A53 @ ~1.7 GHz:**

| Consumer | Rough steady-state cost | Notes |
|---|---|---|
| camhub (UYVY passthrough to loopback) | ~0.1–0.3 core | ~4 MB/frame × 30 fps ≈ 124 MB/s copy; bandwidth-bound, not compute |
| Weston GL compositor | mostly GPU + ~0.1–0.2 core | page-flips, damage tracking |
| lumenos-ui (Qt/QML) | ~0.1 core idle | scene is near-static between gestures |
| ambient video decode + composite | VPU decode (free of A53) + ~0.2–0.4 core | YUV handling + GL texture upload; GPU does the blit |
| **Free for gesture** | **≈ 1 – 1.5 cores** | the budget we must live inside |

**Tier 0 fits trivially:** at 15 fps, each frame is ~1700 strided byte reads out of a 4 MB frame +
O(1700) integer ops + a short ring update. Estimated **< 5 % of one core** in C (the cost is memory
strides, ~60 MB/s, not math). Even the current Python prototype's main waste is the per-sample
`v4l2-ctl` subprocess and full-frame file write — removing those (persistent mmap, sample in-place)
is the single biggest win and keeps Python in low-single-digit %.

**Tier 1 is the thing to police.** A continuous landmark model (~0.8–1.5 cores, §2b) does **not**
fit. The engage-gated design keeps it to short bursts; within a burst, stay in budget by:

- **Downscale + ROI:** never feed 1080p. Crop to the Tier-0 motion centroid and scale to 128–192
  px — inference cost scales ~linearly with pixel count, so a 192² ROI vs a 256² full-frame-ish
  input is a big saving.
- **Frame-skip / run every N:** 5–8 fps, not 30. Hands move slowly enough for engage/select.
- **Early-exit on no-motion:** Tier 0 is the gate; if `score_pct` is at the resting floor, Tier 1
  never runs and immediately tears down its interpreter threads.
- **Int8 quantization:** ~2× over float on A53 [7]; use a quantized model.
- **Thread cap:** ≤ 2 inference threads so ≥ 2 cores remain for compositor + video; otherwise a
  Tier-1 burst visibly janks the ambient video.
- **Watchdog + throttle awareness:** read `/sys/class/thermal` — a sustained Tier-1 burst can push
  the A53s to throttle (the box has no NPU to offload to); back off frame rate if temps climb.

Net: at idle and during normal viewing, gesture costs ~nothing (Tier 0 only). Cost spikes only
during a deliberate engage, when a brief composition hiccup is the acceptable price.

---

## 6. On-device benchmark / qualification plan

**Methodology:** all tests run **only with the user present** (we never auto-touch the Mirror).
Enable the prototype via its marker, run camhub + Weston + lumenos-ui + ambient video as in
production, then exercise gestures. Capture with `pidstat -h -u -r 1` (per-process CPU% + RSS),
`top`/`perf stat` for whole-system, `v4l2-ctl --verbose`/camhub logs for producer fps, Weston frame
timing / a frame-pacing log for jank, and `/sys/class/thermal/*/temp` for throttle. Latency is
measured from a timestamped ground-truth action (clap/marker on video) to the event's `ts_mono`.

**What to measure and acceptance thresholds (proposed, tune on first data):**

| Metric | Method | Proposed acceptance |
|---|---|---|
| Tier-0 CPU% | pidstat on `lumenos-gesture`, idle + active | ≤ 5 % of one core idle; ≤ 15 % during swipe tracking |
| Tier-0 RSS | pidstat | ≤ ~20 MB |
| Swipe end-to-end latency | ground-truth → event `ts_mono` | ≤ 250 ms median, ≤ 400 ms p95 |
| Swipe recognition rate | N scripted open-hand swipes | ≥ 95 % detected |
| Wrong-direction rate | same runs | ≤ 1 % |
| Idle false-trigger rate | leave running in an occupied room, log events | ≤ 1 spurious scene change / hour |
| Wake (G0) latency | approach → `awake=true` | ≤ 500 ms (already ~proven) |
| camhub fps impact | v4l2-ctl/camhub log with vs without gesture | < 1 fps drop; no STREAMON/busy errors |
| Compositor/video smoothness | frame-pacing log during Tier-1 burst | no sustained dropped frames in Tier 0; bounded, brief hiccup acceptable in Tier-1 bursts only |
| Frame freshness | `frame_age_ms` distribution | p95 ≤ ~1.5 frame intervals (~66 ms) |
| **Tier-1 (if built) inference ms** | `benchmark_model --graph=<model> --use_xnnpack=true --num_threads=2` on-device | palm ≤ ~30 ms, landmark ≤ ~65 ms float (confirm/replace the §2b estimates) |
| Tier-1 burst core-cost & thermal | pidstat + thermal during engage | ≤ 1.5 cores, no throttle within a 5 s burst |
| Multi-reader lifecycle | start/stop gesture while camhub + ALS run; restart camhub | no reader lockup, clean reconnect, no producer wedge |

**Deliverable of qualification:** a note like the existing `codex-review/findings-and-policy.txt`
that either (a) clears Tier 0 for default-on, or (b) lists what still blocks it, plus the *measured*
Tier-1 numbers that decide whether Tier 1 is worth building at all.

---

## 7. Risks & open questions

1. **Camera axis vs user axis (blocking for swipe).** The 90°-CW panel mount means the sensor's
   X axis probably isn't the user's left↔right. Must be determined on-device; keep axis/flip
   configurable (§4.5). *Open.*
2. **Dark-room / night scene.** OV5640 is visible-light only; in a genuinely dark room there is no
   luma signal and **no** CV/ML approach on this camera will see a hand. Gestures effectively
   require some ambient light. A ToF/IR sensor + IR illuminator would be a BOM change, not a
   software fix. *Hardware limitation — state to product.*
3. **Third concurrent loopback reader.** The patched `v4l2loopback-0.13.2-mirror` is confirmed in
   the kernel, but codex's reader stop/restart, producer-reconnect, negotiated-stride and
   frame-freshness findings are **still open** and must be re-validated for a long-lived gesture
   reader at 15 fps (heavier than the 0.4 s motion sampler). *Open — do not assume solved.*
4. **ALS exposure-window false swipes.** Non-uniform AEC transitions from `lumenos-lightsensor`
   can inject a false centroid shift; needs the exposure-window flag + frame-skip coordination
   (§4.4). *Open.*
5. **All Tier-1 ms numbers are estimates.** They are scaled from flagship-phone and RPi3+ data
   [1][2][4][5], not measured on i.MX8MM. The go/no-go on Tier 1 depends entirely on the §6
   `benchmark_model` result. If landmark inference is materially worse than ~65 ms, prefer the
   tiny custom open-palm classifier (§2d) over MediaPipe.
6. **Thermal throttling.** No NPU to offload to; sustained ML pins A53s and can throttle, which
   would *also* slow the compositor/video. Tier-1 must be burst-only and thermally aware.
7. **Model provenance / size on a 2 GiB, ~16 GiB eMMC box.** A float MediaPipe bundle is ~14 MB +
   XNNPACK arena; fine on disk, but the interpreter arena + threads add RSS on a 2 GiB box already
   running Qt + Weston + video. Prefer int8. *Quantify in §6.*
8. **Single hand, viewing distance, wide-angle lens.** Vocabulary is intentionally one-handed and
   coarse; fine multi-finger gestures are out of scope on this optics/compute (§1).
9. **Accessibility / discoverability.** With no touch and gesture-only control, the UI must always
   expose the on-screen affordance and keep a non-gesture fallback (the power button, and any
   future companion app) so the mirror is never unusable if the camera is covered/dark.

---

## Sources

Performance claims for ML on this SoC are *estimates scaled from* the following; none is a direct
i.MX8M Mini / Cortex-A53 MediaPipe measurement (hence the §6 on-device tasks):

1. MediaPipe Hands: On-device Real-time Hand Tracking (arXiv 2006.10214), Table 3 — model params &
   per-model latency on Pixel 3 / Galaxy S20 / iPhone 11. https://ar5iv.labs.arxiv.org/html/2006.10214
2. Google Edge — Hand Landmarker guide, Pixel 6 latency (17.12 ms CPU / 12.27 ms GPU).
   https://developers.google.com/edge/mediapipe/solutions/vision/hand_landmarker
3. Qualcomm AI Hub — MediaPipe Hand model card (palm 1.76 M params / 6.75 MB; landmark 2.01 M /
   7.70 MB). https://aihub.qualcomm.com/models/mediapipe_hand
4. element14 Community (AlbertaBeef) — MediaPipe on embedded ARM runs ~3× slower than a laptop,
   ~20× slower than a workstation.
   https://community.element14.com/technologies/ai-machine-learning/b/blog/posts/mediapipe_2d00_01_2d00_models
5. TensorFlow blog — Accelerating TensorFlow Lite with XNNPACK (multi-threaded MobileNet on
   Raspberry Pi 3B+, quad Cortex-A53 @ 1.4 GHz).
   https://blog.tensorflow.org/2020/07/accelerating-tensorflow-lite-xnnpack-integration.html
6. XNNPACK — hand-tuned assembly microkernels for Cortex-A53/A55 (same TF blog as [5]).
7. TensorFlow blog — Faster Quantized Inference with XNNPACK (int8 speedup over float on ARM).
   https://blog.tensorflow.org/2021/09/faster-quantized-inference-with-xnnpack.html

Internal references: `docs/lumenos-camera-sensors.md`, `docs/camera-sensors.md`,
`docs/hardware-reference.md`, `docs/lumenos-video-gpu.md`,
`rootfs/overlay/usr/local/sbin/lumenos-motion`,
`/fast-pool/projects/lumenos-ui/design/design-kit/LumenOS-demo.html` (gesture state machine).
