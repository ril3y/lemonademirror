# Measure the clipped console before changing timings

No cause has yet been established. A missing first character can be a console
layout problem, a framebuffer crop/offset, or a physical active-area shift. The
live kernel is the legacy6.18.60-dirty/CMA128 kernel, not the source-built256
candidate. Keep that identity with every capture.

The bridge override is a concrete lead, not a diagnosis: after deriving timings
from DRM mode, it writes Hsync100/Vsync25/HBP25/VBP20/HFP20/VFP20 at
0x2c/0x30/0x34/0x36/0x38/0x3a. DTS specifies Hsync80/HBP120/HFP80 (horizontal
bridge values additionally depend on dual-link factor), Vsync15/VBP25/VFP5.
Changing a DTS porch alone cannot change a bridge register overwritten later.
The override was required for panel lock, so do not remove it wholesale.

`fbcon=rotate:3` rotates console glyphs270degrees. Apparent portrait-left may
therefore correspond to a NATIVE VERTICAL edge. Do not choose horizontal porch
registers until the measured coordinate mapping identifies the affected edge.

## Exact pattern and capture protocol

Generate files OFF DEVICE into a fresh directory:

```
python3 scripts/generate-display-pattern.py --output /absolute/fresh/patterns
```

This makes native1920x1080 and portrait1080x1920 PNGs and a SHA256/geometry legend.
Each has TL/TR/BR/BL labels, a64px numbered grid, a center cross, and1px edge
rulers. Colored1px rings are inset0white/1red/2green/4blue/8yellow/16cyan/32magenta.
At each edge midpoint, alternating white/black lines encode depths0..63pixels.

Only Claude runs the following display session, after the user agrees and sees
the tone-first transition. It is NOT an instruction to take over the panel now.

1. Before changing the visible session, capture kernel release/cmdline and active
   VT; fb0 name, virtual_size, bits_per_pixel, stride and fbset read-only mode
   including x/yoffset; actual DRM CRTC source/destination rectangles, plane
   FB_ID and connector mode; console rows/columns/font dimensions and rotate
   value. Use existing fbset/modetest query tools if available; no mode-set flags.
   Identify LCDIF by its platform path, never assume card0/card1.
2. On the console display a row with the explicit prefix `|0123456789|Error|`
   starting at terminal column1, plus equivalent rows at a known interior column
   and near top/middle/bottom. Photograph all edges. Record whether the very
   first cell is absent, a partial glyph is missing, or a constant pixel strip is
   lost across many rows. Capture the console's row/column count and font size.
   A screenshot or a framebuffer crop alone cannot show physical panel clipping.
3. In the already qualified Weston rotate-90 session, display portrait.png on
   the full1080x1920 output at EXACT1:1 scale, without fit/crop/letterbox, window
   decoration, overscan or another rotation. Use the existing qualified image
   client/player, verifying its buffer size and destination geometry. If that
   client cannot prove exact geometry, stop this measurement rather than infer
   a porch change from a scaled image. No new unreviewed framebuffer writer is
   needed. Capture the compositor output and an on-glass photo of all four edge
   rulers/corners at the same time.
4. If a native landscape test is needed, use native-landscape.png through a
   separately approved existing native1:1 display path, with its rotation
   recorded. Do not merely feed the landscape file through rotate-90 and call
   the resulting crop an unrotated panel test. Native direct-display writes or
   disabling rotation are a separate user-watched action, not this generator.
5. For EACH physical edge report which ring colors remain, the first/last visible
   coordinate, cropped pixel depth, any opposite-edge black band, and any stretch
   or wrap. Photograph tiny rulers close-up as well as the whole frame. If the
   photo cannot resolve1px, report a bound (e.g.4–8px), not false precision.
6. While the bridge is active, preserve the existing driver-owned regmap dump if
   already exposed in mounted debugfs:0x0a–0x0d,0x18–0x1b,0x20–0x3e. These include
   active size, sync delay0x28/29 and both bytes of sync width. Debugfs regmap may
   return cached values: label it as such. Do not force i2cget/i2cset, bind another
   driver, scan the bus, enable internal test-pattern mode, or write registers.
7. Stop only the agreed test session and restore its known console/VT. Retain
   original pattern hash, raw mode/plane/console metadata and paired image/photo.

## Smallest-fix decision table

| Evidence | Next lane / minimal candidate |
|---|---|
| Console loses one cell but exact1:1 graphical rulers are complete | Inspect terminal dimensions, fbcon rotated margins/font/cursor origin; no panel porch patch |
| Captured framebuffer/compositor image is already cropped | Fix source/destination rectangle, fb offsets or client scaling in the responsible software path |
| Captured output is complete but identical pixels are physically missing for console and graphics | Panel/bridge active-area alignment becomes supported; identify the NATIVE affected edge and compare live registers with intended mode |
| Only one viewer loses edges | Fix that viewer's fit/crop/transform, not global timing |

Once measured, choose one reversible, source-built change in the responsible
layer and compare the SAME pattern before/after. If a bridge override field is
responsible, changing precisely that field while preserving lock-related clock
and LVDS format values may be smaller than changing DTS totals. But no register
value or porch delta is proposed before the evidence exists. The eventual fix
must land in source and the kernel artifact manifest, not just a live I2C poke.
