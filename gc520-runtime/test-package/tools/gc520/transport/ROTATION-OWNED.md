# Experimental owned AR24 rotation: one fixed CCW case

This is an offline proposal for independent review, not a hardware result or
execution approval. New selector rotate-ccw-owned/result262145 accepts only the
fixed aligned8x16 physical source ->16x8 physical target. Both buffers are owned
4KiB cached/force-MMU GEM objects, with plane offset64. Source pitch32, target
pitch64, full origin0/crop, target clip16x8, opacity255/no blend. No V4L2/PRIME,
NV12/CSC, scale, arbitrary-angle CLI, display/KMS/seat operation or60fps claim.

The source uses opaque unique row/column pixel tags and BLUE/GREEN/RED/YELLOW
corners TL/TR/BL/BR. Predicted CCW target corners are GREEN/YELLOW/BLUE/RED.
Only512 image bytes are written; full4096B source and target snapshots verify
all prefix/tail guards. Source is unchanged. The exact prediction is frozen
before any GPU run; mismatch is failure/data, never a tolerated pass.

## Static grounding and inference

Public rnndb defines source/destination rotation width, height, angle and mask
fields. Raw file-only Ghidra12.2/JDK25 analysis of the pinned offline libGAL,
checked against GNU disassembly, ties setter width/height/angle stores to the
actual emitter reads through engine+0x20. Target descriptor is state+0x4090.
The final source rectangle emitter packs its current logical rectangle directly.
The higher worker may normalize relative rotation and split rotated blits into
16-pixel-wide bands. For this sole source-angle1/destination-angle0, full
logical16x8 crop, normalization leaves both angles unchanged; the rectangle
helper rotates1->1 and0->0 (identities), and alignment yields one band.
The worker/helper both append three IDLE_STATE0=0 writes per draw. These are
preserved. Its extra flush/semaphore/stall branch is constructor-gated to
GC320/rev5007, not inferred from this GC520 feature vector.
Angle tables are source{0,4,5,6,1,2}, target source-values<<3.

The numericcase1/source branch of NatureRotateTranslation changes a source
rectangle to(top,Width-right,bottom,Width-left) and returns source angle1;
that bounds operation is mathematical CCW. The source emitter maps angle1 to
hardware field4. Thus physical source8x16 plus transformed source view16x8,
angle4, unrotated target16x8 is the first testable CCW prediction. A real
GPU readback is required to confirm that interpretation; no same-name
Weston rotate-90 assumption is used. The blob is not executed or linked and
no vendor code/instruction sequence is copied into the implementation.

rotation/owned-static-contract.json records offsets, original ELF addresses,
raw export hashes and remaining limitations. Raw Ghidra imagebase0x100000 is
recorded explicitly; subtract it when comparing exported names with objdump.
Decompiler signatures/types are incomplete, so selected field facts were
corroborated against loads/stores, not accepted from C-looking text alone.
REA CLI analysis hit a sandbox Unix-socket bridge denial. The successful
fallback used ordinary Ghidra file-only exports on an owned private Program,
without relaxing the sandbox. These are not REA native Evidence records.

## Narrow encoder and transport seam

The generic M0 validation/encoder is unchanged and still rejects rotation.
A separate lt_rotation_check/encode accepts ONLY this frame and emits94 words:
known PE2D preflush, explicit baseline resets, qualified AR24 COPY state,
source logical window16x8, physical source width8/height16, target width16/
height8, angle word4 (src4,dst0,mirrors0,update masks0), one DRAW16x8, three IDLE_STATE0=0 padding writes, PE2D
postflush. No vendor all-ones reserved-field mask is copied. The2address words
stay0 for the kernel; sorted reloc offsets188/196 target source/destination
BOs at byte64. Source READ; target READ|WRITE; presumed0, implicit sync.

lt_build routes a ROTATE frame only through this exact fixed checker, then
uses unchanged BO binding/relocation validation/sorting. Other frames retain
the existing M0 route. lt_fixture_make has a fixed-case hook; the device CLI
has one new named selector. lt_execute's identify/allocation/cache/submit/
fence/readback/quarantine/cleanup logic and Linux backend are unchanged.
A prime-role attempt with this case is rejected before any backend callback.
The host-only rotation directory remains CPU-only; its disabled encoder is
not repurposed. No production renderer/backend capability is registered.

## Offline checks versus actual proof

The native fake verifies every one of94 command words against a separate
literal specification and checks both relocation/access records. It then
forward-scatters source pixels independently of the production expectation's
existing inverse M0 CPU geometry. Independent Python checks full source,
initial and expected storage bytes and all words. All94 single-bit word
mutations and relocation changes are rejected by the fixed fake.36 descriptor
mutation families reject before encoding; all old transport tests still run.
Every new-path callback failure is injected. Nine ambiguous job/fence outcomes
retain both BO leases with no retry/cleanup/reset. Customer0x204 and each of13
feature-word mutations reject pre-allocation; readback corruption fails exact
comparison. Native ASan/UBSan and ARM compile-only checks are included.

Mocks prove our software wiring and frozen expectation, not that the hardware
implements the encoded interpretation. No actual rotation packet was submitted
by Codex. Source-backed failure alternatives (CW/unchanged) are diagnostic
labels only; no oracle update, automatic angle switch or second invocation.

## Future operator-run boundary

A separate reviewed manifest binds the compiled ARM64 ELF, clean environment,
absolute targetpath, case and500ms fence/12s watchdog. Operator captures staged
hash, measured identity/kernel context, clean fault baseline, audible alert,
one watched RAM invocation, full JSON/stderr/exit, kernel delta and observed
healthy kiosk. No compositor stop or panel takeover is part of this rung.

PASS requires exact intended full-byte target/source, completed fence status1,
exit0/state7/error0/cleanup0, no new GPU/MMU/reset faults and healthy panel.
Wrong pixels after known completion are state8/-EBADMSG and STOP. Any ambiguous
submit/fence is state9/quarantine, no retry/reuse/reset/readback. Outer timeout
is not GPU cancellation. A pass would qualify only this fixed owned full-crop
geometry, not imported/nonzero-crop/clip/blend/CSC combinations or throughput.
