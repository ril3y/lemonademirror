# Fixed panel-size GC520 rotation prototype

This independent opt-in component proposes ONE owned LINEAR AR24 CCW operation:
1080x1920/pitch4320 ->1920x1080/pitch7680, plane offsets64. It does not extend
the generic M0 renderer or the existing small transport. No system/image/UI
hook, PRIME/V4L2/CSC, display/seat operation or performance qualification.

Both owned GEM objects are8298496B, comprising8294400image bytes,64prefix
and4032tail guard bytes. There are no frame-sized stack arrays or serialized
hex snapshots. The process heap owns the small job/context/results; the two
large GEM mappings hold the data. Full readback comparison and CRC consume
EVERY byte in one stable CPU_PREP READ epoch per BO; each byte is read once
for both purposes. Only the first32 mismatches per BO are retained, alongside
complete mismatch/guard counts. The expected generator is independently
verified against Python forward-scatter bytes and frozen hashes.

## Source grounding

The previous owned8x16->16x8 field4 CCW case passed a reviewed GPU readback.
That proves that tuple only. This proposal retains the same physical/source
rotation fields, absolute source coordinates, COPY ROP, disabled blend,
angle/mirror update masks and padding. The static vendor higher helper splits
rotation into16-pixel destination-X bands: source origin(bandX,0), logical
size16x1080, matching destination(bandX,0..bandX+16,1080). Here120bands fit in
one1764word stream and one submission. Address operands are zero placeholders
for two sorted kernel relocations188/196 at BO byte64, presumed0. Implicit
sync stays enabled; no softpin/userptr or arbitrary input packets.

The source/target register facts and relative-angle/rectangle helper trace are
recorded in the earlier rotation/owned-static-contract.json and evidence
handoff. No vendor source/blob is linked or compiled. Pitch4320 and7680 plus
offset64 satisfy the inspected vendor AR24 low2/low4-bit alignment branches.
Physical width1080 is not silently rounded to1088, and no crop compensates for
padded storage. A large-layout hardware readback is still required.

## Isolation and lifecycle

Only files under transport/panel are new. Existing4KiB fixtures,1MiB old size
limits, old device entrypoint, identity/submit/fence/cleanup implementations
and M0 sources remain byte-identical. This component uses its own strict
fixed-layout builder and fixed-size Linux mapping backend. It does not widen
the old backend limits. A separate binary is named le2d-panel-device.

The13 measured feature words and customer0 identity gate are copied exactly;
no override or looser hwdb variant. Both GEM allocations are cached+force-MMU.
CPU_PREP/FINI bracket initialization and readback. PREP may retry EINTR up to
the same finite bound as the small transport; SUBMIT is never retried.

A500ms finite fence wait must be followed by SYNC_IOC_FILE_INFO status1.
Any submit/fence/clock uncertainty before known completion quarantines BOTH
owned leases, with no readback, retry, reuse, unmap, GEM_CLOSE or reset.
Cleanup also refuses attempted/in-flight contexts. OS process exit releases
references; it is not job cancellation. A known-completion readback/clock/
FINI failure may clean up but is never a pixel pass. Normal teardown uses the
exact8298496B mapping length, and all cleanup errors remain visible.

Initialization has a5s absolute CPU_PREP budget; known-completion readback
has another5s CPU_PREP budget. These are not watchdogs around arbitrary kernel
calls or CPU loops. The separate operator manifest supplies an outer12s
watchdog, which cannot prove cancellation of blocked/queued GPU work.

Reports distinguish requested allocation size from successfully acquired BO
and mapping counts. Stage identifies the last attempted operation. Packet/
band counts remain0 until the fixed packet is built. There is no hidden
fallback to a small allocation, CPU rendering or another GPU.

The API/context is single-use and not concurrent/reentrant. The command line
accepts only the fixed case, renderD128 and timeout500. Separate review and
watched/tone-first operator protocol are still required for each real run.
RAM-only work can fault shared graphics; the observer and kernel health checks
remain external to this binary. A full-size RAM pass would prove correctness,
not scanout, sustained frame rate, CSC/rotation combinations or60fps.

## Offline build and checks

`make check` compiles/runs ONLY the native fake-UAPI host executable. Its
launcher refuses other basenames, non-native ELF (before binfmt), and device/
loader imports before execution. The fake verifies all1764words against an
independent literal golden, both BO access/relocation records, and generates
its output through a separate band-by-band inverse scatter. Python verifies
all source/expected bytes using forward scatter. Every word's one-bit mutation,
40 descriptor families, binding/relocation mutations, every callback failure,
10 post-submit uncertainty modes, profile mutations, source/target/guard
corruption, partial allocation/map failures and bounded JSON are checked.

`make CC=aarch64-linux-gnu-gcc BUILD=build-arm64 all device` is compile/link
ONLY. Neither target executable nor its help is launched by any build/check
rule. The device target is explicit; this directory is not registered with
the root build, image, compositor, player or service.
