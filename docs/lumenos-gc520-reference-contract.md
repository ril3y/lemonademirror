# GC520: what the pinned legacy references actually establish

Offline source analysis,2026-12-06. Input is public `etna_viv` commit
`ee40262d76532dc89ede9a97412ea00fb6ce20c9`, staged by Claude. No legacy program,
device query, GPU packet, target executable or display session was run. Current
M0 packet support at this legacy-reference checkpoint was clear/copy only; this
report did not promote a family. The later Armada-backed premultiplied AR24-over
host encoder is scoped separately in [the M0 report](lumenos-gc520-m0.md).

The references supply concrete register emission, not a completed GC520rev5341
driver or a pixel-correctness/performance result on the Mirror. They use the
older `viv_open(VIV_HW_2D)`/galcore interface. Retain their useful state evidence
while replacing transport with a separately reviewed modern DRM adapter later.

## Alpha: exact state, different input contract

`attic/test2d/bitblt2d_alpha.c` constructs source alpha in40..100 with a green
channel of192. The RGB values exceed alpha, so these are **straight-alpha**
pixels. Its destination starts opaque black. The example then enables both
PE2.0 premultiply bits. This is different from our already-premultiplied widget
contract, and does not test constant/global opacity or translucent destinations.

Selected constant writes, independently decoded from the example:

| Register | Address | Reference value |
|---|---:|---:|
| SRC_CONFIG | `0x120c` | `0x06000006` |
| DEST_CONFIG | `0x1234` | `0x00002006` |
| ROP | `0x125c` | `0x0030cccc` |
| ALPHA_CONTROL | `0x127c` | `0x00000001` |
| ALPHA_MODES | `0x1280` | `0x32110000` |
| COLOR_MULTIPLY_MODES | `0x12d0` | `0x00000011` |
| ROT_ANGLE | `0x12bc` | zero |
| GLOBAL_SRC_COLOR / GLOBAL_DEST_COLOR | `0x12c8 / 0x12cc` | zero / zero |
| PE_CONTROL | `0x12d8` | zero |

The mode word contains NORMAL/INVERSED blend selections and older PE1.0 color
multiply bits; the PE2.0 color-multiply register additionally enables source and
destination premultiplication. The low SRC_CONFIG format bits are the example's
PE1.0 compatibility field; M0's stricter PE2.0-only draft omits them deliberately.
Do not change M0's mock to accept an arbitrary legacy stream as though it were
one of the recorder's validated frame plans.

The XML's INVERSED blend-mode brief refers to source color and resembles the
separate COLOR_INVERSED brief; the example uses it for alpha compositing. That
text alone does not settle all factor-selection semantics. Merely clearing a
premultiply bit and calling the result UI source-over would be an assumption.

Next alpha experiment should isolate a narrow tuple: AR24 premultiplied source,
opaque RGB/ARGB destination, identity geometry and global opacity255. Keep the
source-exact straight-alpha vector as a separate reference case, not the UI
case. Later RAM comparisons need0/1/127/128/254/255 alpha, unequal RGB channels,
already-premultiplied inputs, opaque/translucent destinations and repeated
overlap. Add global opacity only after those factors are understood. No candidate
alpha vector is enabled by this source inspection.

`tools/gc520/reference/source_audit.py` checks seven pinned input hashes, extracts
these ten writes without executing C, and compares them to an independent
fixture. Its optional C output contains20 constant assertions, compiled with
native and AArch64 compilers using `-fsyntax-only`. Those checks establish numeric
encoding, not blend equations or GPU behavior.

## Rotation: useful legacy example, incomplete coordinate proof

`bitblt2d_rotate.c` enables SRC_ROTATION_CONFIG, supplies source width/height,
disables destination rotation and leaves ROT_ANGLE zero. Its canvas is256×256,
with a200×200 destination rectangle beginning at28,28; the source image is read
from an external PNG. This is a reference for the older source-rotation method.
It does not prove the arbitrary non-square crops, all four orientations or
90-degree CSC/filter fusion needed by a portrait compositor.

`doc/2d.md` explicitly distinguishes that older mechanism from ROT_ANGLE and
notes hardware-support uncertainty. The source therefore does not justify
equating one angle enum with our clockwise logical-to-native mapping. Keep
asymmetric corner-labelled, padded, non-square RAM fixtures; compare every
transformed pixel, crop and guard before translating a whole-output plan.
The compositor still owns one output mapping; do not apply a second transpose.

## Planar conversion: YV12, two passes, RGB intermediate

Despite the broad relay label, `filterblt2d_fromplanar.c` uses **YV12**, not NV12:
three separately allocated Y/U/V planes and DE_FORMAT_YV12. The first horizontal
filter pass writes an ARGB temporary of destination-width × source-height; the
second vertical pass reads that temporary and writes final ARGB. The example
explicitly leaves newer one-pass filtering for later.

NV12's enum exists in the register database, but that is not a demonstrated
two-plane address/stride recipe or proof of fused CSC/rotation. In particular,
do not guess whether an unused V-address slot may be omitted, cleared or needs
a valid dummy relocation. Prove the chosen PE2.0 NV12 path separately, including
the single-FD/two-image-plane case exported by our decoder.

There is a command-model distinction worth carrying into the driver:

| Operation path | How it starts | Bounds/state consequence |
|---|---|---|
| Clear/bitblt/stretch | DRAW_2D packet after state | Uses the corresponding drawing-engine rectangle semantics. |
| Video rasterizer | A write to VR_CONFIG (`0x1294`) | Horizontal start is **zero**, vertical start is one. Writing zero is not a harmless reset. |

The sample says ordinary DE clip/source-origin/source-size registers are not
used by its rasterizer path. It programs VR source-image bounds, fractional
origins and target windows instead. It uploads a17×9 coefficient table, padded
to77dwords, for a quantized separable filter. A future damage/clip implementation
must adjust those VR windows and source mapping; setting only DE_CLIP cannot be
claimed to protect neighboring widgets. Multiple clip rectangles may require
several invocations and additional work.

The existing M0 decoder rejects VR registers; keep it that way until there is a
distinct modeled launch operation. Never use a generic “initialize every state
register to zero” pass that includes a kick register. BO bindings, bounds and
all required state must be complete before a launch write.

## Scale and color oracles need separate definitions

`stretchblt2d.c` computes each Q16.16 stretch factor as
`((source_extent-1)<<16)/(destination_extent-1)` and uses STRETCH_BLT. This
differs from M0's deliberately defined top-left nearest oracle
`floor(destination_index*source_extent/destination_extent)`. Destination extent1
also makes the legacy formula divide by zero. Do not use a passing nearest
oracle as evidence of this stretch path's sampling phase or rounding. A future
encoder needs a named filter/sampling contract, degenerate-size rules and an
independent software model for the actual selected arithmetic.

The document's601 coefficient list includes a truncated green equation; its
other coefficients also differ slightly from M0's explicit generic Q8 reference.
Do not reconstruct the missing text silently or change the CPU oracle merely
to make a future hardware output pass. Preserve both identities, then establish
the actual matrix/range/rounding behavior with synthetic RAM color/chroma cases
and a declared tolerance. Nothing here qualifies full-range, HDR or custom CSC.

## Performance consequence: this particular recipe can lose

Take a1920×1080 source shrinking to a640×360 PiP at30fps. Ignore padding/cache,
filter rereads, references, decode writes and final scanout common to alternatives.
The example's horizontal-first RGB temporary has640×1080 pixels:

| Transfer | Nominal bytes per frame |
|---|---:|
| Read source YUV420 | 3,110,400 |
| Write then read RGB temporary | 5,529,600 |
| Write final RGB PiP | 921,600 |
| Subsequent GL read of RGB PiP, for M1 | 921,600 |
| Total M1-style preprocessing + GL handoff | **10,483,200** |

That is314.5MB/s at30fps before excluded traffic. The simple existing GC600
model—read NV12, write full-source tiled YUYV, then sample PiP-sized YUYV—moves
about231.6MB/s for those stages. Under these stated assumptions, replaying the
legacy two-pass RGB recipe adds roughly**82.9MB/s**. Real filter sampling and
cache reuse need measurement; this is not a DRAM saturation or fps result.
The model assumes usable YUV420 input for each path. Any NV12→YV12 repack needed
to run the literal legacy example would be additional work and is not proposed.

This strengthens the earlier priority: benchmark a cheap M1 preprocessing
experiment honestly, but aim longer-term for direct final composition or a
proven lower-pass path that actually removes traffic. A separate2D engine may
still free GC600 scheduling time while increasing DDR traffic. Do not advertise
one-pass CSC+scale+rotate because a one-pass capability bit exists.

## Modern transport boundaries

Do not compile/run the legacy test programs or install galcore. They use direct
GPU addresses, blocking finish calls and external input/output files. Some
examples include unexplained unaligned state writes at address1; they are not
reviewed NOPs to copy into a modern stream.

The planar example clears unused U/V addresses to zero between passes. In the
inspected mainline command-parser path, those address states require relocations
even when the literal value is zero. MMUv2 has a different validation path, but
that does not justify dropping BO address/lifetime checks. A DRM adapter must
use a reviewed per-format strategy for unused slots, BO-backed relocations and
correct read/write flags, without weakening kernel validation.

The old document's CPU-mediated synchronization discussion is historical.
Current mainline etnaviv already has per-core schedulers, shared reservations
and fence fds; do not impose a blocking CPU finish after every operation solely
because the old example did. Conversely, a successful submit is not completion
or a safe release event, and the previously documented queued-job-on-error case
still requires quarantine.

## Next implementation gate

Keep M0 defaults and current declines unchanged. The next host packet addition
should expose a **source-exact experimental reference tuple** separately from
the production surface contract; pair it with independent decoded-state checks
and a clearly named CPU model. Then add only the specifically resolved UI tuple.
NV12 rasterizer launch, filtering/clip rules and rotation fusion each need their
own modeled operation and lifetime requirements before an actual M1 transport.

No image hook, compositor registration, readiness change, device transport or
hardware authorization follows from this report or its successful source audit.
