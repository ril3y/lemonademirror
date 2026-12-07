# Owned NV12 BT.601 smoke candidate

Offline prototype, hardware UNQUALIFIED. A separate fixed-case client; no generic
M0 capability, image/renderer readiness or default selection changes. No device
execution belongs in `make check`, including help or ARM binaries via binfmt.

The first smoke is deliberately narrower than general CSC. Source is linear
NV12 32x8, both planes in one owned 4096B BO, Y offset256/stride64, UV
 offset1024/stride64. Destination is owned AR24 32x8, offset64/stride128 in
another4096B BO. UV is constant64/192. The61 legal luma codes were selected
BEFORE capture where six independent plausible limited601 coefficient/rounding
models agree exactly. This avoids making rounding-model selection the first
layout test. Poison0x5a fills all source gaps/padding; target starts0xa5.

Frozen full4096B CRCs: source668815915, expected target2629818167.
SHA source eb2946bc24f49f91ecbbd6723fcd23e5573ea70fcd3cc095a7f579b082104661;
SHA target 68ebd4beb3d3e0ab7feaafda1d55bf4804b941b19a9a7708bb02afeadcef4c85.
The independent CPU fixture rejects UV swap,709,ignored chroma and wrong pitch.
A pass DOES NOT identify general coefficient precision, rounding, chroma siting,
edge sampling or arbitrary NV12 layout support. A broad varied-chroma diagnostic
is a separately reviewed next case, never an automatic second submission.

## State and source grounding

104 words, one draw, three sorted kernel relocations188/196/204: sourceY+256,
target+64, same sourceUV+1024. Two BOs, sourceREAD/targetREAD|WRITE, presumed0,
implicit sync, no softpin/userptr/import or fd from CLI. Linear absolute source
format17 at PE20 format field24..28, YUVUV order0; target AR24, COPYROP0xCC,
blend/scaling/rotation off. Normal601 PE_CONTROL0 explicitly owns all defined
mode/mask/UV fields without writing vendor reserved-ones literals. Baseline
qualified reset/dither/clip/geometry/flush structure is retained.

Public etna_viv rnndb @ee40262d76532dc89ede9a97412ea00fb6ce20c9 grounds format17,
Y/UV registers and PE_CONTROL. Static inspection of pinned libGAL SHA75bba34b...
corroborates the format mapper, second-plane setter and emitter, alignment and
stride/factor writes. Original ELF VA0xbabf8 emits UV address0x1284/stride0x1288
and skips V for NV12. Format factors from0xb4260 are Y1/UV1/V0; the emitter
also writes0x12980=64 and0x129a0=64 through the plain register writer0xa2340.
Those high pitch/factor registers are vendor-observed, not named in pinned
rnndb; the exact packet is therefore a new hardware experiment, not previously
qualified merely by public register names.

Original ELF VA0x8b678 selects a static GC520 database row5 matching the measured
model520/rev5341/product5202/customer0/eco0 tuple. Its PE20 flag is1 and force
YUVRGB context flag0 (entry+0x17c bit52 -> context+0x2dc), grounding the normal
unblended PE_CONTROL0 branch. This is STATIC branch inference, not a runtime
vendor query or equivalence to all live GET_PARAM features. Old vendor feature
enum indices differ; no old enum is substituted for the live profile. No force
flag, feature override or relaxed gate is added. Extra tiled/source-address
state is not invented; source TILED0 selects the linear path. No extra V-plane
address write is emitted for two-plane NV12.

Raw Ghidra file-only exports and checked instruction/table anchors are external
research records, not REA-native Evidence. They are not vendor code shipped in
this source patch, and no vendor blob executes. See source-contract.json and
handoff csc-static-report.json. The conservative source addresses256/1024,
strides64 and width32 satisfy every inspected NV12 alignment branch.

## Lifecycle and limits

New lc_execute reuses the reviewed owned4KiB lifecycle, copying only the helpers
it needs into this isolated component. Existing transport/panel/timing/M0 sources
are unchanged. Exact customer0+13-word profile; select by GET_PARAM, not core or
node ordering. Two cached+force-MMU GEM BOs, CPU_PREP/FINI for setup/readback.
One submit,500ms subsequent finite fence wait and successful SYNC status1.
No retry. Any submit/wait/status/clock uncertainty BEFORE known completion
quarantines BOTH leases, no readback/reuse/unmap/GEM_CLOSE/reset. Cleanup refuses
attempted/in-flight/quarantined states. After known completion, errors may
clean up safely but cannot pass. Full snapshots of both BOs are taken inside
CPU_PREP READ before cleanup, even for wrong pixels; output carries both byte
arrays and per-BO match/CRC. No forensic re-run should be needed just to see
first mismatch bytes. Process exit/watchdog is not GPU cancellation.

CLI accepts only --device /dev/dri/renderD128 --case nv12-601-owned-smoke
--timeout-ms500 (separate argv tokens as in manifest). No arbitrary cases,
formats, sizes, timeouts, job counts or imports. Linux backend allows only the
render-node/ioctls needed here. Linked prior common objects contain unused
prototype symbols, but this entrypoint and backend offer no foreign/VPU path.
There is no camera, decode, compositor/master/seat, scanout or service action.
RAM jobs can still fault shared graphics; operator review and the established
watched/tone-first protocol remain essential.

## Offline checks

`make check` executes ONLY guarded native fake-UAPI. Full104-word literal packet,
all3relocs, frame/layout mutations, callback faults, ten uncertainty modes,
exact profile negatives, guard/source/drawn corruption and cleanup refusal.
C vs independent Python full-source/target parity. ASan/UBSan supported; LSan
is disabled in the sandbox because it cannot operate under ptrace. ARM binaries
are compile/static-review only. check_host.py also works under python3 -I.
Fake arithmetic is not hardware evidence. A captured PASS qualifies only this
fixed smoke, not full CSC/CSC+rotation/foreign producer/throughput/scanout/60fps.
