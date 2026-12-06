# GC520 M0 host foundation

Implementation lives in [tools/gc520/m0](../tools/gc520/m0/README.md).
Status: **host-only, no device transport, no GPU qualification**.

The first isolated milestone supplies a C static library with bounded frame
validation and experimental clear/copy plus source-mapped AR24-over recording, a native RAM test
client, symbolic BO relocations and CPU reference operations for alpha, RGB
rotation, limited-range NV12 CSC, nearest scaling and a combined CPU sequence.
Unreviewed packet families explicitly decline; reference implementations are
not a software fallback or proof of corresponding hardware operation.

Whole-frame validation precedes recording. Address placeholders remain zero;
storage IDs/generations and access are separate metadata. No render-node open,
DMA-BUF import, GPU submit, DRM master, modeset, clock change or query exists in
this component. There is no target install/service/profile or image hook.

Native strict-warning checks and the independent packet-to-RAM mock pass94
assertions in the first milestone; the descriptor/mock hardening extends this
to131; the source-mapped opacity255 AR24-over slice extends this further
to349 assertions. Native AddressSanitizer/UBSan also pass; LeakSanitizer is disabled
because the host sandbox cannot support its ptrace-based leak examination.
AArch64 compilation and descriptor ABI assertions pass, but its executable
was **not run**. The host runner verifies ELF architecture before execution and
refuses that cross-built binary, including on hosts with binfmt enabled.

This implements the pure validation/recording subset of the proposed
ACCEL-BACKEND seam, not live probe/import/prepare/compose/retire. The existing
GC600 GL path remains default. The next review gates are remaining alpha/rotation/
NV12/filter packet semantics and source/trace provenance, then a separately
reviewed RAM-only DRM transport with layout/lifetime/fence/deadline handling.
GPU tests remain later authorized user-watched/tone-first sessions. No implied
approval of hardware execution, production integration or held Rust changes.

## Residual gates from the pinned legacy references

The next source slice is documented in
[the pinned reference contract](lumenos-gc520-reference-contract.md). Four
specific limits apply when translating those examples into new M0 packet families:

- `filterblt2d_fromplanar.c` uses three-plane YV12 and two-pass filtering through
  an RGB intermediate. It is not a direct two-plane NV12 recipe or proof of
  combined CSC/scale/rotation.
- `bitblt2d_rotate.c` demonstrates older source-rotation state on a square canvas
  with ROT_ANGLE zero. It does not establish arbitrary portrait crops,270degrees
  or the compositor's precise logical-to-native mapping.
- `bitblt2d_alpha.c` supplies straight-alpha pixels and enables premultiplication.
  Our widget surface contract is already premultiplied; constant/global opacity
  and translucent destinations also need separate state/equation validation.
- `doc/2d.md` has a truncated601 green equation and coefficients that differ from
  the explicit generic CPU reference. Do not silently reconstruct or replace the
  oracle; establish target matrix/range/rounding with an independent comparison.

The new source audit checks selected constant state words; it does not execute
those programs or qualify a GPU operation. The later Armada-backed tuple described below does not generalize these examples.
Keep the remaining packet-family refusals and the no-device-transport boundary. The rasterizer's launch/window
model and modern relocation/fence handling are additional constraints detailed
in the linked contract. These findings do not change image or build readiness.

## Armada premultiplied-alpha source slice

The pinned xf86-video-armada XRender PictOpOver consumer supplies ONE/INVERSED
blend factors with alpha mode `0x31000000`, alpha enable1 and PE2.0 multiplication
disabled. The host recorder now supports only premultiplied AR24→AR24 OVER at
opacity255, no mask, unscaled/unrotated LINEAR geometry. Its existing crop/clip
model is retained. This is a source-mapped experimental encoder, not GPU alpha
qualification. Global opacity, XR24 OVER, rotation, CSC and filtering decline.

The host suite compares 35 source/destination alpha boundary combinations,
unequal channels, clipped crops, repeated overlaps, state transitions and guard
bytes against an independent RAM model. It rejects straight-alpha state,
premultiply/global-alpha mutations and unsupported top layers before RAM writes.
The source receipt and syntax-only generated-header assertions are in
`tools/gc520/m0`. See that README for the exact contract and residual silicon
rounding, import, lifetime and fence gates. No transport, target execution,
service/image hook or readiness promotion was added.
