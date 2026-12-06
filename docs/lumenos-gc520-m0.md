# GC520 M0 host foundation

Implementation lives in [tools/gc520/m0](../tools/gc520/m0/README.md).
Status: **host-only, no device transport, no GPU qualification**.

The first isolated milestone supplies a C static library with bounded frame
validation and experimental clear/copy packet recording, a native RAM test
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
to131. Native AddressSanitizer/UBSan also pass; LeakSanitizer is disabled
because the host sandbox cannot support its ptrace-based leak examination.
AArch64 compilation and descriptor ABI assertions pass, but its executable
was **not run**. The host runner verifies ELF architecture before execution and
refuses that cross-built binary, including on hosts with binfmt enabled.

This implements the pure validation/recording subset of the proposed
ACCEL-BACKEND seam, not live probe/import/prepare/compose/retire. The existing
GC600 GL path remains default. The next review gates are exact alpha/rotation/
NV12/filter packet semantics and source/trace provenance, then a separately
reviewed RAM-only DRM transport with layout/lifetime/fence/deadline handling.
GPU tests remain later authorized user-watched/tone-first sessions. No implied
approval of hardware execution, production integration or held Rust changes.
