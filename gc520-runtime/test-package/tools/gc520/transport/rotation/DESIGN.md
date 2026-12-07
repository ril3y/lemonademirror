# Non-square rotation contract and pending hardware lowering

## Scope and interface

This is the frozen host-side skeleton queued after A2b1. The compositor may
supply immutable M0 image/storage identities and generations, crop, destination
rectangle, clip and deadline in a later adapter. This helper implements only
single-surface mathematical geometry and expected pixels. It has no transport,
import/fence lease, deadline scheduler or whole-scene acceleration policy.
A future backend must validate the complete frame and decline before submit
when any format/modifier/CSC/premultiplication/clip/transform/lease is unsupported.
The GL backend remains qualified default. No image hooks or capability flags
are changed by this patch.

First hardware rotation rung should be owned AR24 -> owned AR24 COPY, one
non-square rotate, no blend, no global opacity, no scale, no NV12 or foreign
import. Passing A2b does not qualify rotation; each subsequent combination
requires its own byte and guard test before scanout/performance claims.

## Coordinates, without hardware-angle assumptions

Coordinates have top-left origin, x right, y down. For a source surface W x H:

- Mathematical clockwise: (x,y) -> (H-1-y,x).
- Mathematical counterclockwise: (x,y) -> (y,W-1-x).
- Output dimensions are H x W in both cases.

Crop is half-open (x,y,w,h). Rotate that crop locally, then place its rotated
pixels at dst.x,dst.y. Destination size must be h x w. Destination clip is a
half-open target-space rectangle. No scaling, negative coordinates, wrap or
in-place source/target aliasing is accepted. Empty clip intersection is a valid
CPU no-op; it does not imply a GPU job should be issued.

For hardware that expresses a crop in the FULL rotated source, the bounds are:
CW (H-y-h, x, h, w); CCW (y, W-x-w, h, w). The planner exposes these bounds
separately from destination coordinates so lowering cannot accidentally use
local-crop coordinates as a whole-surface origin. CPU reference inversely maps
target pixels back into the LOCAL crop; C/Python test oracles forward-scatter
source pixels independently and test whole storage, not only drawn pixels.

LR_CLOCKWISE=90 and LR_COUNTERCLOCKWISE=270 are semantic API values, NOT
Vivante register enum values. The observed upright Weston rotate-90 setting
does not establish which hardware source/destination rotation convention to
program. A future corner-labelled panel test must confirm physical orientation.

## Frozen asymmetric fixtures

Source is 7x5, pitch32, offset64 in 4096B guarded storage; crop(1,1,5,3).
Target is10x9, pitch64, offset80 in another guarded4096B storage; dst(3,2,3,5).
Two variants per direction: full clip(0,0,10,9) and clipped(2,3,5,3). Every
source row/column has a unique byte pattern and all pixels have alpha255.
Crop corners TL/ TR/ BL/ BR are BLUE/ GREEN/ RED/ YELLOW.
For CW, target crop corners TL/TR/BL/BR must be RED/BLUE/YELLOW/GREEN;
for CCW they must be GREEN/YELLOW/BLUE/RED. No pixel value is interpolated.
Row padding, allocation prefix/tail, untouched target pixels and source bytes
must remain exact. Frozen hashes/CRCs are in fixture-identities.json.

The host suite also exhausts every crop of source dimensions1..6 x1..5,
both directions, three clip layouts (including no intersection), comparing
C inverse mapping against a separate C forward scatter. Rotated crop bounds
are checked against transformed four-corner extrema. Independent Python
construction checks all six4096B source/initial/result fixture buffers.
37 malformed descriptor families decline without CPU writes or encoded words.
Separate size/null/alias/large portrait planning cases are included. Portrait
1080x1920 -> physical1920x1080 is a descriptor-only case, not a GPU test.

## What the primary sources establish

Pinned etna_viv rnndb/state_2d.xml enumerates DE_ROT_MODE ROT0=0, ROT90=4,
ROT180=5, ROT270=6, plus FLIP_X/Y. SRC_ROTATION_CONFIG at0x1208 has width
and bit16 rotation enable. SRC_ROTATION_HEIGHT0x12b8 and destination-height
0x12b4 carry16bit heights. ROT_ANGLE0x12bc has source bits0..2, destination
bits3..5 and source/destination mask fields bits8/9. Destination rotation
config is at0x1230. These declarations give register fields, not a complete
non-square operation sequence, coordinate interpretation or silicon result.

The pinned attic/test2d/bitblt2d_rotate.c uses a256x256 target/source example,
SRC_ORIGIN(28,28), source rotation-enable, source/dest heights, and ROT_ANGLE=0.
Its square geometry does not distinguish swapped extents or direction, and
cannot justify simply changing ROT_ANGLE to4/6 for portrait cropped images.
Pinned Armada etnaviv_op.c explicitly disables rotation in its operation setup;
its working COPY/OVER evidence supplies no missing portrait rotation sequence.

Static inspection of the offline vendor libGAL gco2D_SetColorSourceEx and
SetTargetEx locates stored orientation/dimension state but not the final
register emitter or crop/address adjustment. It does not prove GC520 customer0
combination support. No vendor instructions/source are copied or linked here.
The blob hash and open input hashes are recorded separately. rea RE-MCP is
not available in this session; binutils static inspection remains possible.

## Lowering work required next

1. Trace the stored source/target orientation through vendor register emission
   and any rectangle/address transformation, or find an adequate open reference.
   Separate old bit16 rotation vs full-rotation feature paths. Ground which
   dimensions are original, aligned, rotated and source/target-relative; confirm
   rotation mask polarity, pitch constraints and source-origin relativity.
2. Produce a reviewed source-mapped packet builder for ONE direction/fixture.
   Preserve measured customer0/exact13word gate; no feature forcing or TS/linear
   debug overrides. Owned BO transport/fence/relocations remain unchanged.
3. Freeze an ARM64 artifact, full expected bytes/hashes, exact one-shot manifest,
   native fault tests, sanitizers and compile-only ABI evidence. Do not register
   a runnable device case while the lowerer is an unsupported stub.
4. Operator-only watched/tone-first run: one bounded RAM job, exact source and
   target guard/readback, fence status1, no GPU/MMU/reset faults and healthy panel.
   Stop on mismatch, timeout or uncertainty; no automatic retry, angle guessing,
   blend/CSC escalation or scanout. RAM-only jobs can still affect shared graphics.
5. Only after correct pixels: other direction/nonzero crop/clip and imported
   storage combinations; then NV12 CSC/rotation combinations, presentation and
   full-panel frame-time measurements. Host correctness is no60fps claim.

## Performance implication

A separate full-frame32bit rotate staging pass would read+write8 bytes/pixel:
16.59MB/frame, about0.995GB/s at1920x1080x60, before compositing/scanout traffic.
That is an avoidable-cost hypothesis, not measured DRAM traffic. Prefer fused
rotate+COPY/CSC/composite only where independently proven; a naive pre-rotation
intermediate can be slower than the existing GC600 final composite. This first
rung establishes semantics, not that a separate rotate pass is worthwhile.
