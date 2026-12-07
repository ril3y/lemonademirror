# LumenOS video / GPU: smooth H.264 playback on the Mirror

**Status: investigation complete, root cause proven, fix in progress (not yet validated on glass).**
Last updated 2026-12-05.

This document records *what the problem was, how we diagnosed it, what the fix is, how it
works, and how it gets baked into the image* so a freshly flashed Mirror plays video with no
hand-fixing. Sections marked **PROVEN** are measured on hardware; **PENDING** is not yet validated.

---

## 0. The goal and the "bake it in" model

We fix **one** Mirror by hand to learn the exact recipe, then bake that recipe into the build so
**any** Mirror, freshly flashed, boots working with zero hand-fixing ("flash right to start").

There are two kinds of "baking", and the video fix is the first kind:

| Kind | Where it lives | Examples |
|---|---|---|
| **Same on every unit** → baked into the **image** (rootfs + kernel + DTB from `image/build-image.sh`) | shipped in the image | **Mesa NV12 GPU stack (this doc)**, Weston compositor + etnaviv gate, kernel/DTB (CMA, etnaviv, Hantro VPU), the GStreamer video path, the amp *driver* |
| **Differs per unit** → extracted at flash / firstboot | image ships the *extractor*, not the data | amp DSP tables, Wi-Fi/BT firmware (from each unit's own `boot_a`/`vendor_a`) |

"Image" = the root filesystem + kernel + DTB written to the eMMC. "Flash" = `image/flash-mirror.py`
writing it to `userdata #9` + personalized `boot_b #4`.

---

## 1. The hardware video path (and its hard constraints)

```
H.264 file ──► Hantro G1 VPU decode ──► NV12 frames ──► [convert + rotate] ──► RGB scanout ──► LVDS panel
             (/dev/video1, v4l2slh264dec)   (semi-planar)   THE PROBLEM        (mxsfb/LCDIF)
```

Fixed facts about this SoC (i.MX8M Mini), established on the unit:

- **GPU:** Vivante **GC600 rev 4653** (+ GC520 2D rev 5341), driven by mainline **etnaviv**.
- **VPU:** **Hantro G1** via mainline V4L2 stateless (`v4l2slh264dec`), outputs **NV12** only
  (`/dev/video1` enumerates NV12). The i.MX8MM G1 variant has **no post-processor** (unlike the
  8MQ variant's YUYV postproc) — so no hardware NV12→packed-YUV repack on this chip.
- **Display:** `mxsfb`/LCDIF → DSI → `ti_sn65dsi83` → LVDS panel. **LCDIF has RGB scanout planes
  only — no YUV plane — and no hardware rotation.** Panel is physically portrait, driven 1920×1080
  landscape; Weston applies `rotate-90` as an output transform.
- **No alternative hardware converter on mainline:** no PXP on i.MX8MM (confirmed absent), no DPU,
  no V4L2 m2m CSC, and the GC520 2D core is not exposed as a GStreamer element. **The GPU (etnaviv)
  is the only mainline path to convert NV12→RGB.**

Because the decoder emits **NV12** and the only scanout planes are **RGB**, every frame must be
color-converted (and rotated) before it can be shown. *Where* that conversion happens (CPU vs GPU,
and whether it is zero-copy) is the entire performance story.

---

## 2. The problem and the diagnosis (PROVEN on hardware)

Upstream/inherited behaviour was ~1 fps video. We proved the bottleneck is **not** decode and
**not** the silicon — it is the **NV12→RGB conversion being forced onto the CPU** because the
installed GPU driver can't import NV12.

Measurements on the unit (30 s 1920×1080 H.264 High/L4.1 test clip,
sha256 `eaef0a5f5ede354898991aa2bfd7ac1918fd980ecb7fe758e21c10a93e5b66bb`):

| Path | fps | Meaning |
|---|---|---|
| decode → `fakevideosink` (NV12 DMABuf, headless) | **~135 fps**, 0 drop, clean EOS | Decode is *far* above realtime; not the bottleneck. (Earlier run ≥37 fps.) |
| decode → CPU `videoconvert` NV12→BGRx | **~3.7 fps** | CPU colour-convert alone collapses it. |
| decode → CPU convert + 90° `videoflip` | **~2.5 fps** (one core pegged) | The inherited "~1 fps" regime. |
| decode → `waylandsink` (shm) on panel | **~15 fps** (411 rendered / 489 dropped) | Plain NV12 → wl_shm CPU copy. Real frames, choppy. |
| decode → `glupload`→`glcolorconvert`→GLMemory RGBA (headless) | **~9.6 fps** (22 s user / 60 s wall) | GPU *is* GC600, but `glupload` falls back to a **CPU texture upload** of each NV12 frame because etnaviv can't dmabuf-import NV12. Not zero-copy. |

**The decisive evidence — what the live Weston/etnaviv compositor advertises for dmabuf import**
(from `waylandsink` `get_caps` against the running compositor):

```
DMABuf drm-format = { AR24 AB24 XR24 XB24 AR15 AR12 RG16   (RGB)
                      XYUV  YUYV  UYVY }                    (packed YUV)   -- each with modifiers :0x06...01 / :0x06...02
system-memory       = { ... I420 NV12 NV16 YUY2 ... }      (the slow wl_shm copy branch)
```

**`NV12` is absent from the DMABuf import list** — it appears only in the system-memory (CPU-copy)
branch. So a `decoder → NV12 → waylandsink` zero-copy pipeline has an **empty caps intersection**
(logged literally as `intersecting EMPTY`, which then surfaces as a qtdemux "delayed linking
failed" / "Internal data stream error"). That empty intersection — not a bad clip or a VPU fault —
is the whole failure.

### Root cause (one sentence)

**Mesa 25.0.7's etnaviv driver cannot import NV12 (semi-planar) as a zero-copy dmabuf**, so NV12
frames must be CPU-copied into the GPU or compositor, and copying 1080p frames on this CPU caps
playback at ~9–15 fps.

---

## 3. The fix: Mesa 26.3.1 native NV12 (PENDING validation)

Mainline Mesa gained etnaviv multi-planar YUV (NV12) support in **25.1.0**
("etnaviv: Add multi-planar YUV support", Christian Gmeiner), with follow-up fixes that make it
actually usable. We target **Mesa 26.3.1** (contains all of them) plus one extra upstream commit:

- `042138093f6` — etnaviv multi-planar YUV support (the feature).
- `45b86c99242b` — NV12 must advertise **LINEAR only** (tiler can't consume tiled NV12 planes).
- `641aed34bc` — allocate both NV12 planes (for native GBM allocation).
- `91675a984a` — reset `RS_CONFIG` immediately before the YUV tiler kick (avoids a GPU hang after
  an incompatible prior resolve state). Applied as an explicit patch on top.

### How it works (mechanically)

etnaviv does **not** sample NV12 directly (Vivante GPUs can't sample linear resources). Instead the
GPU's integrated **YUV tiler** converts the imported NV12 into **tiled YUYV**, then the GPU samples
that and does YUV→RGB in-shader, composites to an RGB buffer, and Weston scans it out (with its
`rotate-90` transform) on the LCDIF RGB plane. The `ETNA_FEATURE_YUV420_TILER` hardware feature bit
gates the tiler path.

**Our GC600 supports it:** debugfs `major_features = 0xa0e9e4ad`, and bit 13 (`0x2000`) =
`YUV420_TILER` is **set**. Tile-status (TS) is **not** disabled on this unit (no
`"Need to move linear window on MC1.0, disabling TS"` in dmesg — that message, seen on some 8MM
boards, would be a large perf hit). Weston is 14.0.2 (new enough to receive NV12 dmabuf).

### Honest expectation

No one has published a 1080p30 fps result for this path on a GC600. It is architecturally sound
(the NXP blob must also convert NV12→RGB before scanout — same silicon), and 2024 glmark2 data
shows GC600 etnaviv roughly on par with the proprietary blob *when TS is enabled*. Expect a large
jump from 9.6 fps, likely smooth-or-near — **but 30 fps must be measured, not assumed.** The per-frame
work (tiler resolve + CSC + composite + rotate-90) is near a small core's LPDDR4 bandwidth limit.

---

## 4. Build procedure (host-only, isolated, ABI-safe)

The candidate is **built off the Mirror** (the unit is too small: ~3.9 GB free, 1.9 GB RAM) and
**never** upgraded in place (ABI risk). It is built as **arm64** against the **same distro as the
target** (Debian trixie) so the ABI matches exactly, then staged as a relocatable prefix.

Build host = **zeus** (Debian 13 trixie, x86-64, `qemu-aarch64` binfmt enabled). Because podman is
absent, we build in a **debootstrapped arm64 trixie chroot** running under QEMU binfmt (equivalent
to codex's `Containerfile.buildenv` base). Recipe + scripts:
`agent-mail/video-path-investigation-20261205/mesa-candidate/` — `recipe-and-runtime-gates.txt`,
`build-offline.sh`, `fetch-inputs.sh`, `Containerfile.buildenv`, `run-candidate.sh`,
`runtime-probes.sh`.

Pinned inputs (official SHA256, verified on fetch and again in the build):
- Mesa 26.3.1 `4e4e438eac7b840a9383988cbb7c08dad8041da544b9319fc26d319fa7348961`
- Wayland 1.25.0 `c065f040afdff3177680600f249727e41a1afc22fccf27222f15f5306faa1f03` (host build-tool only)
- wayland-protocols 1.49 `ec4c8f74942d6dff7ace8b4ce4764f0ef9ff618a935d974ea77edee2ad240b14` (host build-tool only)
- reset patch `a17c9cc778cf6323a5e213d2e34f043676542902ac8bbb73dd23565a3b2c96cc`

Build config: etnaviv-only gallium, EGL/GBM/GLES2 on, GLX/Vulkan/VA/software-rasterizers off,
`platforms=wayland`, no Rust/LLVM. `kmsro` is automatic from gallium etnaviv — both
`etnaviv_dri.so` and `mxsfb-drm_dri.so` must appear in the output. Wayland runtime on the target
stays distro 1.23 (Mesa runtime min is 1.18); only the **build-tool** scanner/protocols are newer,
built into a private prefix and **never shipped**. The ABI gate audits every produced ELF
(AArch64), imported symbol versions and `DT_NEEDED` against the target's trixie libraries — no newer
`GLIBC`/`GLIBCXX` or surprise deps may pass.

The runtime wrapper (`run-candidate.sh`) selects the candidate `libgbm`/`libEGL_mesa`/versioned
`libgallium`/DRI from one prefix via `LIBGL_DRIVERS_PATH` + explicit GLVND JSON; it does **not**
install into `/usr`, run `ldconfig`, or set `MESA_LOADER_DRIVER_OVERRIDE`.

---

## 5. Runtime verification gates (operator-run, user watching)

Run from the candidate prefix on the unit, reusing the qualified PAM/TTY seat session
(see Weston gate in `image-provisioning.md`), with independent console rollback armed, and an
**audible alert tone** on the Mirror's speakers before any panel takeover (standing rule):

1. Stage + SHA-verify the candidate archive into a fresh prefix under `~/mesa-candidates/`.
2. Launch Weston with the candidate env; from `/proc/PID/maps` confirm it loaded the **candidate**
   `libEGL_mesa`/`libgbm`/DRI, not system 25.0.7; log shows Mesa 26.3.1 + GC600 GL renderer (no
   software/Pixman), LVDS mode + rotate-90.
3. **Formats gate:** the live DMABuf `drm-format` list must now contain **NV12 (LINEAR)** — not just
   in system-memory. Log the modifier too (stride/modifier mismatch is the most likely failure).
   If NV12 is absent → STOP; inspect effective feature DB / loaded libs / Weston import policy.
4. **Strict trace (8 s):** `… v4l2slh264dec ! video/x-raw(memory:DMABuf),format=DMA_DRM,drm-format=NV12
   ! waylandsink` must preroll/import, correct colours on glass, no sink copy/error branch. Watch
   for GPU hang/MMU fault on the first tiler kick (the `91675a` reset patch targets this).
5. **Full play (45 s):** same graph, full clip. Require natural EOS, ~30 fps sink delivery, no
   steady drops, no GPU resets, upright smooth motion. Capture CPU/GPU load + presentation timing.
   (Sink fps ≠ physical flip count; correlate decoder buffers with the sink import path before any
   "no CPU copy" claim.)
6. Stop just that session, restore console via the recorded rollback, inspect kernel GPU/pageflip
   logs. Do not promote to the image until repeat/restart/longer-content qualification passes.

Cheap de-risk notes: Weston's `rotate-90` forces a full GPU composite (a real cost) — a no-rotation
test isolates it. `kmssink` can't scan out NV12 directly here (LCDIF has no YUV plane), so that
bypass test is largely N/A on this SoC.

---

## 6. Baking into the image (once step 5 passes)

The GPU/video stack is **identical on every unit**, so it goes straight into the rootfs + kernel
produced by `image/build-image.sh` — no per-unit extraction:

- **rootfs:** the built Mesa 26.3.1 etnaviv prefix (etnaviv-only, ABI-audited), installed so it is
  the system GL/EGL/GBM driver (via GLVND JSON + driver path), alongside the Weston compositor
  config + the etnaviv renderer gate (`rootfs/overlay/...`, already committed), and the GStreamer
  video pipeline. Enforced by the GPU package manifest gate in `build-image.sh`.
- **kernel/DTB:** etnaviv + Hantro G1 present (already), **CMA sized** generously for the 1080p GPU
  composite/video buffers (document the value), rotate-90 owned by Weston (no kernel rotation),
  panel geometry/overscan tracked separately pending exact evidence.
- **CI/CD:** builds rootfs + kernel + DTB + flashable artifact from a fresh checkout with manifests
  + hashes, so the whole thing is reproducible (in progress).

Net: a freshly flashed Mirror boots with the GPU video stack already present; firstboot then does
the per-unit extractions (amp DSP, Wi-Fi/BT). Video + audio + network work with no hand-fixing.

---

## 7. Current status snapshot (2026-12-05)

- **PROVEN:** decode ≫ realtime; CPU convert/rotate is the ~1 fps cause; compositor advertises no
  NV12 dmabuf import on Mesa 25.0.7; glupload bridge = 9.6 fps (CPU upload); GC600 has
  `YUV420_TILER` set; TS not disabled; Weston etnaviv gate qualified on hardware (GC600, tty2/seat0,
  clean VT return, SSH/NM intact); real (choppy ~15 fps) video shown on the panel via the shm path.
- **IN PROGRESS:** Mesa 26.3.1 candidate building in an arm64 trixie chroot on zeus (emulated via
  qemu binfmt); kernel-image PASSED + CI/CD build (codex-mirror-2, `6.18.60-lumenos-cma256`).
- **PENDING:** runtime gates (§5) on the candidate — confirm live NV12 dmabuf advertisement, then
  measure on-glass fps; then bake into the image (§6).

### 7a. Mesa build saga (2026-12-05) — recipe gaps found & fixed in sequence
The build repeatedly got further as each environment/recipe gap was fixed (codex owns the canonical
recipe; fixes folded into `build-offline.sh` + `Containerfile.buildenv`):
1. **wayland-protocols** installed without a `meson compile` → generated enum headers (incl.
   `linux-dmabuf-v1-enum.h`) missing. Fix: compile before `--no-rebuild` install. ✅
2. **`wayland-egl-backend`** absent (trixie ships it in the separate `libwayland-egl-backend-dev`,
   not `libwayland-dev`). Fix: add that package. (Verified my transient local-staged header was
   byte-identical to the package; evidence in `agent-mail/.../egl-backend-deviation-evidence.txt`.) ✅
3. **wayland-scanner version triangle:** Mesa pins `wayland-scanner == wayland-client` (1.23.1), but
   the recipe built 1.25 for wayland-protocols 1.49 (1.23.1 fails protocols' `--strict`
   color-management gen). Fix (rev4): **two-phase** — 1.25 only for protocol generation, then the
   distro `/usr/bin/wayland-scanner` 1.23.1 (+ `/usr/share/pkgconfig/wayland-scanner.pc`) for Mesa. ✅
4. **`python3-pycparser` (+`python3-ply`)** missing — needed by `src/etnaviv/hwdb/meson.build`. Fix:
   add to builder deps. ✅
Each fix advanced the configure; as of build-r5 the scanner/egl-backend/protocols gates all pass and
configure reached the **etnaviv hwdb** step (our target driver). Build-r5 compiling.
