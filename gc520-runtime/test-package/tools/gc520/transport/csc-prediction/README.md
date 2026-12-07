# Frozen independent CSC prediction (case327683)

NEW isolated client, same GPU packet/runtime. No generic M0/reference/driver/
image/default change. The first two CSC captures failed standard601 exactly;
the fitted Q8 candidate below reproduces both complete4096B targets, but those
samples are already observed. This fixture and whole-buffer prediction are
frozen BEFORE new hardware capture, not fitted to its result.

C=Y-16, D=U-128, E=V-128. For each channel, floor after addition, then clip0..255:
R=(298C+410E+128)//256
G=(298C-101D-209E+128)//256
B=(298C+519D+128)//256; A=255.
Input codes are NOT preclamped. Negative intermediate arithmetic is defined
portably by clamping the final numerator before nonnegative C division. This
new lc_fixture computes the candidate expectation explicitly, rather than
changing the generic M0 BT601 reference. The device comparison for this NEW
case uses that candidate, exactly, without tolerance. Prior clients keep their
original failed comparisons and are not retroactively turned into passes.

Source32x8, NV12 linear, Y+256/UV+1024/bothstrides64; targetAR24+64/pitch128;
two owned4KiB BOs. Same104word packet, relocs188/196/204, one draw, no changed
hardware state. execute.c/Linux/golden and lc_build source body match the prior
smoke/matrix; reused ARM runtime.text bytes match. Exact customer0+13word gate,
cache epochs/implicit sync/fence/quarantine/cleanup remain unchanged. No blob,
import, decode, camera, rotation, scaling, blending, KMS, seat or service path.

Fixture: xorshift32 seed0x43534337, generated independently of the new result.
Chroma rows0/1 use nominal PRNG UV16..240 and per-pixelY16..235, with one neutral
anchor. Row2 uses legal boundary chroma andY16/17/234/235. Row3 uses explicit
raw0..255 stress, including out-of-nominal Y/U/V. Guards/padding remain poisoned.
There are256pixels/252distinctYUVtriplets,229positions with inputs absent from
BOTH prior fixtures,27shared anchors,197actuallynominal and59out-of-nominal.
Tags allocate128PRNG,64legal-edge,64raw-stress pixels;5stress pixels happen
to be nominal. Both odd and even pixel positions are observed, but odd crop
origins, different dimensions/strides/modifiers remain unqualified.

SourceCRC3789709095, SHA
ffc55f18c52d16894c7a985a9362669813e282458dd70f61b33edcea5bacbf6b.
Candidate targetCRC3271763429, SHA
04617bf28aebd6a0d7747596b7d90de954539ff0a2e27cdcc4775350c79441e1.
Full4096B buffers frozen. All bytes, including guards, must match for prediction
PASS. Raw-code mismatches stay failures; nominal-only/alternative fits are
DATA, never a whole-fixture pass. A different internal clamping behavior may
require another model and independent validation; do not hide it with tolerance.

Independent review reconstructs the source and candidate bytes exactly and
verifies both prior captures. Coefficient uniqueness is conditional on bounded
affine searches. Scaling coefficients4/16 preserves algebra, not evidence of
hardware precision. This fixture cannot distinguish output bias128 from129;
a match validates this independent prediction, not a unique internal arithmetic
rule over every possible YUV triplet. More geometry/domain validation remains.

New fixed CLI: --device /dev/dri/renderD128 --case
nv12-601-unseen-prediction --timeout-ms500 (tokens per manifest). One submit,
500ms subsequent finite fence/status1,12s outer watchdog. No retry. Pre-known-
completion uncertainty quarantines both leases with no readback/reuse/teardown.
Known completion wrong pixels are state8/-74 with complete snapshots before
cleanup. Neither timeout nor process exit proves GPU cancellation. Existing
watched/tone-first protocol and external clean-kernel/original-UI criteria apply.

Offline387native+387ASan/UBSan fake assertions,35ARMUAPI assertions; guarded
native fake only, ARM compile/staticinspection only. LSan disabled under
sandboxptrace. Fake arithmetic follows the candidate and is not hardware proof.
The generic GPU/default readiness fields stayfalse, even when this limited
prediction matches. Full-frame CSC/combinedrotation, decoded/foreign input,
producer/fence lifetime, sustained performance and scanout/60fps remain open.
