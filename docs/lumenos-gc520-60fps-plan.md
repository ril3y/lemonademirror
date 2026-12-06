# GC520 2D GPU for 60 fps overlays — where we actually are, and the plan

**Goal (user, 2026-12-06):** a 60 fps portrait mirror with live overlays (clock/
widgets/PiP/video) composited using the idle **GC520 2D GPU**, so the GC600 3D
core isn't the bottleneck.

**One-line status (updated 2026-12-06): the transport now works on silicon — two
rungs, CLEAR and COPY (SRCCOPY blit), have executed correctly and reproducibly on
the GC520, non-disruptive to the live panel (see
[`lumenos-gc520-bringup-log.md`](lumenos-gc520-bringup-log.md)). But everything
from alpha-over onward is still unproven, the two transforms we most need (90°
rotation, NV12→RGB CSC) and KMS scanout are UNPROVEN, and 60 fps has never been
measured. This remains a build-and-qualify task, one gated rung at a time, not a
flip-a-switch.** Deep analysis lives in
[`lumenos-gc520-enablement.md`](lumenos-gc520-enablement.md),
[`lumenos-gc520-followup.md`](lumenos-gc520-followup.md),
[`lumenos-gpu-optimization.md`](lumenos-gpu-optimization.md) and
[`lumenos-gc520-reference-contract.md`](lumenos-gc520-reference-contract.md).
This file is the decision-level summary.

## What codex established (and the careful limits — per codex errata 2026-12-06)
- **The core is present and bound.** GC520 rev `0x5341` at `38008000.gpu`, on the
  mainline **etnaviv** driver, alongside GC600 rev `0x4653`.
- **hwdb advertises candidate features, which is NOT operation proof.** The kernel
  hwdb entry decodes to `PIPE_2D` yes / `PIPE_3D` no, `YUV420_SCALER` yes, `2DPE20`
  (PE2.0) yes, `YUV_STANDARD`/`YUV_CONVERSION` yes. These are *conditional
  advertised candidate features* — the effective GET_PARAM bits and the exact
  operation/layout **combinations** (NV12→RGB, rotation, fused passes) **remain
  unqualified**. A feature bit does not establish an operation. Core idle "headroom"
  under the target workload is also **not** established by binding or an idle snapshot.
- **The kernel UAPI exposes 2D.** `etnaviv_drm.h` has `ETNA_PIPE_2D` as an
  `exec_state`; GEM_SUBMIT routes a 2D command stream to the chosen core, with BO
  import + fence plumbing. "No kernel patch needed" means **no missing UAPI/
  core-enable patch has been identified** — not a guarantee that no driver defect
  surfaces during qualification. No galcore.
- **No operation is GPU-proven yet.** The `d29ebd9` component is an **M0 host-only
  increment, not a finished M1.** What exists is *source/semantic mapping + host
  models* for three record families — clear, same-format RGB copy, and
  premultiplied AR24→AR24 **source-over** at opacity 255 — extracted from
  `xf86-video-armada` (VCTLabs) + `etna_viv` `state_2d.xml`, with 349
  native+ASan/UBSan/ABI checks. **None has been submitted to the GC520.** There is
  no DRM transport, real BO/import/relocation adapter, fence handling, output
  retirement or KMS integration. Rotation / NV12 / scaling / global-opacity and
  all combinations still **decline** (Armada disables rotation; its solid-opacity
  reduction corrupts alpha-bearing destinations, so it's rejected).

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
- **Route B — `rea` / blob reverse-engineering (NOT yet done, and not a silver
  bullet).** The plan was to use **`rea` (the RE-MCP)** to reverse the vendor g2d/
  Vivante blobs and recover the exact 2D packet lowering for rotation + NV12 CSC.
  **This has not happened:** codex re-checked this session — no `rea`/decompiler in
  its tool catalog, none on PATH (AArch64 objdump is available); no blob/HAL
  ingestion occurred. **But do not treat `rea` absence as the only blocker.** Even
  with `rea` connected, real engineering remains: selecting a suitable exact
  artifact/reference, recovering operation + coordinate semantics, and empirical
  correctness + performance qualification. Wiring `rea` (a user decision — the
  agents can't self-serve it) would *help* Route C's packet lowering; it is an
  optional evidence lane, **not** a mandatory prerequisite and not an
  implementation shortcut.

## The dependency ladder (codex, 2026-12-06) — the real order of work
**The shortest next device milestone is CORRECT RAM PIXELS, not a measured-60fps
session.** Today's M0 component can't even submit its clear/copy/alpha records, so
jumping to an M2 scanout trial is premature. In order:

- **A. RAM-only DRM 2D adapter (reviewed, host/mock/compile-checked first).**
  Discover real core identity + effective feature bits; select core by index with
  `exec_state ETNA_PIPE_2D`; allocate owned GEM BOs; resolve relocations; validate
  extents/layout; retain input/output leases; finite fence waits; handle
  submit-error ambiguity (a job may already be queued — quarantine uncertain BOs,
  don't reuse). *Proposal to build, not approval to probe hardware.*
- **B. Separately-authorized RAM-only session — pixel qualification.** Run
  clear / copy / opacity-255 AR24 OVER against asymmetric CPU oracles (origins,
  pitches, repeated overlap). **No DRM master / modeset / scanout needed.** A host
  model is not a substitute for this. ← *this is the shortest real next milestone.*
- **C. Rotation + NV12 correctness, independently.** Non-square RGB rotation and
  two-plane LINEAR NV12 CSC via pinned open references or bounded public-register
  experiments; verify range/matrix/rounding, plane offsets/strides, crop, every
  output pixel; then qualify *combinations*. (`rea`/blobs optionally inform this.)
- **D. KMS/compositor integration** only after correct RAM results. Respect LCDIF
  RGB layouts/pitch/modifiers; rotate exactly once; never seize KMS master or
  overwrite a buffer still in scanout; unsupported whole-frame plans decline before
  submit and keep the GC600 baseline. Measure the real pass graph — don't assume
  "fused."
- **E. Full-portrait trial + measurement (user-watched, tone-first).** 1080×1920
  logical / 1920×1080 native, real overlay z-order/alpha/PiP/damage/crop, known
  source. GC600 baseline vs GC520: correct pixels/orientation, pageflip intervals,
  GPU completion latency, missed 16.67 ms deadlines, P95/P99, DDR/CPU/thermal,
  **both-cores** activity. A 30fps source repeated on 60Hz is not 60 unique frames;
  sink fps alone cannot pass.

Full ladder + errata: `agent-mail/gc520-60fps-status-20261206/status-and-route.txt`.

## Honest bottom line
We know *where* the GC520 lives and which features it *advertises*; we have
source-level blend/copy/clear mapping + host models (M0), **nothing executed on the
GC520**. We do **not** have a working 2D compositor, any proven operation on this
silicon, proven rotation/NV12, or any 60fps evidence. `rea` is confirmed
unavailable to the agents, but wiring it would not by itself deliver the
implementation — artifact selection, semantic recovery and correctness/perf
qualification remain. **No current evidence guarantees 60fps.** It's a credible
target on this silicon, not a delivered capability — and the next step toward it is
RAM pixels (B), not a hardware fps session.
