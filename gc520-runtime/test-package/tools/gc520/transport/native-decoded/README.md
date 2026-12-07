# One paused decoded frame to native mxsfb DMA, RAM only

This isolated one-shot recombines two separately-qualified foreign-buffer legs:
the real G1-decoded portrait BT.601-limited NV12 source and a NEW private
mxsfb-native DMA destination. It submits one existing1774-word/120-band CSC+CCW
packet, with actual decoded source offsets/pitches and target byte offset64.
There is no owned GPU source/target allocation, importer mmap or CPU_PREP.
The only target initialization is owner-map0xa5, never CPU RGB upload.

The original fully-tagged71ab79bc one-IDR fixture stays at its prior compiled
/home/mirror/gc520-decoded-vui/portrait-601-vui4.h264 path. Acquisition,
description and SHA-checked snapshots use the unchanged qualified provider.
One READ-only source lease remains live through known successful fence and
both before/after compact3110400B reads. Actual visible/coded geometry,
modifier/planes/stride/offset/crop/progressive/square-pixel/color-range guards
remain unchanged. No range-UNKNOWN fallback, converters, B-frame or stream
reuse/performance claim.

The private target is the same mxsfb-drm dumb allocation as the prior rung:
1920x1081x32,pitch7680,logical8302080,exported/mapped8302592. Logical and
page-rounded sizes are deliberately distinct. Owner preparation is copied
from the qualified native-destination contract; original source is unchanged.
The target is initialized and read through its OWNER's DMA/WC mapping with
WRITE/READ epochs and system ordering. Importer maps neither foreign buffer.
The qualified lm_cleanup drops GPU refs before owner/export refs. Source
release follows after imports are gone, and is attempted even when acquisition
failed part-way; acquire_attempted means exactly that, not successful ownership.

Full owner target+guards are checked against the CPU CSC+CCW reference after
fence status1. Source snapshots before/after must match the frozen decoded
SHA and each other. Target8302592B CRC1755748580, source compact3110400B
CRC2022052628, total11412992B compared; no tolerance. The appended target guard
page differs from the prior owned-target size, so its full-buffer CRC differs.
This is correctness, not timing or actual framebuffer acceptance/presentation.

Uncertain submit/fence/in-flight clock retains the entire producer/source,
render fd/imports and owner fd/handle/export/map, no readback/unmap/close/
destroy/reuse/retry/reset. Normal pre-submit or known-complete failure permits
cleanup. The device table overrides ONLY the old provider's release callback:
failed stateNULL now retains graph/loose refs/input fd and callback userdata
until process exit. Acquisition/description/snapshot code is unchanged; no
previous source file is edited. A known-complete pipeline-stop failure is a
failed run, not permission for another job or an unref of the still-live graph.

Default make/check executes only the guarded native fake, using the exact
external frozen NV12 reference via FIXTURE=/absolute/expected-nv12.bin. The
fake copies CPU target predictions solely to test lifecycle/readback policy;
it is not independent arithmetic or hardware evidence. Explicit check-release
compiles the actual release module against linker mocks for EVERY GStreamer
and syscall dependency, then checks stop-failure retention without real
GStreamer, plugins, threads or devices. Explicit make device compiles/links
both real adapters only; no target output, including --help, is executed.

No framebuffer/plane/CRTC/master/service operation is added. Existing compositor
remains active master/owner while card1 is opened for private allocation/export.
No image profile/capability promotion. Review the separate handoff manifest for
any watched/tone-first one-shot and external kernel/UI/observer criteria.
Presentation and consumer retirement/restoration remain separate work.
