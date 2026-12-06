# GC520 2D GPU for 60 fps overlays — where we actually are, and the plan

**Goal (user, 2026-12-06):** a 60 fps portrait mirror with live overlays (clock/
widgets/PiP/video) composited using the idle **GC520 2D GPU**, so the GC600 3D
core isn't the bottleneck.

**One-line status: the route is mapped and the hardware is capable, but nothing
drives the GC520 yet, the two operations we most need (90° rotation, NV12→RGB
CSC) are UNPROVEN, and 60 fps has never been measured. This is a build task, not
a flip-a-switch.** Deep analysis lives in
[`lumenos-gc520-enablement.md`](lumenos-gc520-enablement.md),
[`lumenos-gc520-followup.md`](lumenos-gc520-followup.md),
[`lumenos-gpu-optimization.md`](lumenos-gpu-optimization.md) and
[`lumenos-gc520-reference-contract.md`](lumenos-gc520-reference-contract.md).
This file is the decision-level summary.

## What codex established (proven)
- **The core is present and bound.** GC520 rev `0x5341` at `38008000.gpu`, on the
  mainline **etnaviv** driver, alongside GC600 rev `0x4653`. Kernel hwdb identity
  decodes to: `PIPE_2D` yes / `PIPE_3D` no, `YUV420_SCALER` yes, `2DPE20` (PE2.0)
  yes, `YUV_STANDARD`/`YUV_CONVERSION` yes. So the silicon *can* do NV12→RGB
  conversion, scaling and alpha blend. Use its GET_PARAM results as truth, not the
  table.
- **The kernel UAPI already exposes 2D.** `etnaviv_drm.h` has `ETNA_PIPE_2D` as an
  `exec_state`; GEM_SUBMIT routes a 2D command stream to the chosen core, with BO
  import + fence plumbing. **No kernel patch, DTS change, or galcore is needed.**
- **One blend operation is justified from clean open source** (committed at
  `d29ebd9`): premultiplied ARGB **source-over** (XRender PictOpOver) with the
  PE2.0 alpha state — extracted from `xf86-video-armada` (VCTLabs) + `etna_viv`
  `state_2d.xml`. This is the M1 seed.

## The gap (why it is NOT usable yet)
1. **No userspace 2D renderer exists.** Mesa Gallium selects the **GC600** for GL/
   EGL and Weston's GL renderer runs on GC600; selecting the etnaviv device
   differently does **not** turn the GC520 into a renderer. No `libg2d`/PXP/
   galcore renderer is in the image. Something must be *written*.
2. **Rotation (90°) and NV12 CSC are unproven** from clean open source. The panel
   is landscape 1920×1080@60 physically, portrait by a mandatory 90° transform.
   A naive separate GC520 "pre-rotate the whole RGB frame" pass can make DDR
   traffic and latency **worse**, not better. The win, *if* it holds, is a single
   2D **convert+rotate+composite straight into the scanout target** — unproven.
3. **60 fps is unmeasured.** Every doc flags this: the one scoped result was 30fps
   NV12 covering ~31.6% of the panel (1080×607), not full-portrait + overlays at
   60. 30fps source legitimately repeats on a 60Hz panel; that is not 60fps.
4. KMS planes don't rescue us: the LCDIF primary is RGB-only, no rotation; an RGB
   **overlay plane** exists (AR24 etc., LINEAR) but no NV12 scanout and no plane
   rotation. A pre-rotated RGB overlay is a *maybe*, with alignment/scaler quirks.

## Two routes to close the gap
- **Route A — clean mainline etnaviv 2D client (current path).** Build a small
  etnaviv DRM 2D client (ETNA_PIPE_2D), grow from the proven source-over through
  the operation ladder (M1→M2→M3 in `lumenos-gc520-enablement.md`), qualify
  rotation + NV12 CSC + fences on hardware, then wrap it as a Weston renderer only
  if measurements justify it. Prior art for *structure*: the NXP `weston-imx` g2d
  renderer (does NV12+blend+rotation) — but it calls the **vendor libg2d API**,
  not mainline etnaviv, so it is a porting reference, not a drop-in. **Do not
  install galcore/libg2d on this unit** (replaces the kernel owner, needs a
  matched stack).
- **Route B — `rea` / blob reverse-engineering (NOT yet done).** The original plan
  was to use **`rea` (the RE-MCP)** to reverse the vendor g2d/Vivante blobs and
  recover the exact 2D packet lowering for rotation + NV12 CSC that clean open
  source hasn't yielded. **This has not happened: `rea` is not exposed to the
  codex agents** (see memory `rea-not-available`), so the blob path is currently
  blocked at the tooling level, not the engineering level. If Route A stalls on
  rotation/NV12, wiring `rea` to the agents is the unblock — a decision + setup,
  not something the agents can self-serve today.

## Next steps (shortest path to the 60fps goal)
1. **Decide the route.** Route A is in motion; Route B needs `rea` wired first.
   They can run in parallel (B informs A's packet lowering).
2. Route A M1: finish the etnaviv 2D client command-stream for source-over +
   begin NV12 import (reuse the Hantro decoder's NV12 DMA-BUF).
3. Route A M2 (**the make-or-break**): prove NV12-convert **+** 90°-rotate **+**
   composite into scanout, with correct fences/format/stride — the operation we
   have no clean-source proof for.
4. **One user-watched, tone-first hardware session** to *measure*: full-portrait
   video + overlays, GC600-GL baseline vs GC520-2D, record real frame times /
   pageflip intervals / DDR traffic / missed deadlines. Sink fps alone does not
   pass. Only this establishes whether 60fps is reachable.
5. If Route A can't prove rotation/NV12: escalate the `rea` wiring decision.

## Honest bottom line
We know *where* the GC520 lives and that it *can* do the work; we have one proven
blend. We do **not** have a working 2D compositor, proven rotation/NV12, or any
60fps evidence, and the `rea` blob route was never started because `rea` isn't
available to the agents. 60fps-with-overlays is a credible target on this
silicon, not a delivered capability.
