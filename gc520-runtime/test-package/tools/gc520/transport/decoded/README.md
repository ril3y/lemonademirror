# One decoded G1 frame into the GC520 fused path

This opt-in diagnostic is separate from the managed compositor, image, media
player and generic M0 capabilities. Default `make check` runs only the guarded
native fake backend. The explicit device target compiles and links a runner;
no Makefile rule runs it, including `--help`. Hardware execution needs the
operator's reviewed, watched, tone-first session. Producing this patch does not
authorize that session.

The fixed graph is `appsrc -> h264parse -> v4l2slh264dec -> appsink`. It feeds
one SHA256-pinned portrait H.264 IDR, pauses, and retains the resulting sample.
The compressed bytes are copied into appsrc after hashing; decoded pixels are
never CPU-written or uploaded as the GC520 source. The decoder factory must
come from v4l2codecs 1.26.2 and report `/dev/video1`. Only the videoparsersbad
and v4l2codecs plugins are explicitly loaded. General plugin scanning and the
external scanner are disabled. v4l2codecs still enumerates media topology and
codec devices: this is device activity, not an offline or read-only command.
No raw camera node is selected.

The appsink allocation callback requests `GstVideoMeta`. This is necessary:
the upstream 1.26.2 H.264 decoder has a copy branch when downstream cannot
handle its padded layout. The received sample must actually have DMA_DRM
linear NV12 caps, one DMA-BUF memory, two video-meta planes, pitches 1088,
visible size 1080x1920, progressive/square pixels, zero-origin full-visible
crop and explicit BT.601 limited-range colorimetry. Unknown/709/full-range,
multiple memories, negative strides, other modifiers/pitches/crops or corrupt
frames decline before GC520 submission. Metadata width may be 1088 for the
coded right padding; the GPU's qualified physical-width state remains 1080.

The negotiation request deliberately omits width and height. GStreamer probes
the capture queue's coded dimensions (1088x1920) before it publishes the visible
1080x1920 output state. Pinning visible dimensions in this intermediate query
made the original request intersect to empty and abort before any GC520 work.
The received sample still passes all fixed visible-size and plane-layout gates.
The optional `check-caps` native core-only test reproduces that empty
intersection and tests the production request string against both stages; it
disables plugin scanning, verifies no external plugins were loaded, and never
constructs an element, decoder, pipeline, allocator or device.

Plane offsets are `GstMemory.offset + GstVideoMeta.offset`. Their complete
padded extents must fit both the logical memory view and the actual DMA-BUF
size, with 64-byte base alignment and no overlap. All arithmetic is bounded
before pointer access. The duplicated fd's identity must match the sample's
original fd and stay unchanged. There is no arbitrary CLI fd or layout.

The read-only source snapshot copies only active Y and UV bytes into compact
CPU reference arrays inside balanced exporter START/END READ epochs. It never
maps through the etnaviv importer or writes the source. Hantro vb2's sync
callbacks can be no-ops; the actual exporter allocation/mmap attributes and
kernel provenance still matter. These epochs are not a general proof for all
foreign exporters. Both snapshots must match the frozen software-decoded
SHA256. The scalar CSC+CCW oracle also matches an independent NumPy forward
transform over all 8,298,496 target bytes.

Only the target is allocated by etnaviv. Source import uses the retained
producer fd with PRIME_FD_TO_HANDLE. The builder reuses the qualified 1774-word,
120-band packet byte for byte, changing only its two source relocation offsets
to validated producer plane offsets. The template's internal 8.3MB binding
size is not asserted for the imported source; `ld_validate` separately checks
its real bounds. Source BO access is READ, target READ|WRITE, relocations are
sorted, presumed addresses are zero, and implicit sync is retained.

One submit is followed by a 500ms finite fence wait and status==1 validation.
After known completion the target is CPU_PREP READ checked, including guards,
then CPU_FINI'd. A second source snapshot proves active source bytes unchanged.
The final comparison count is 11,408,896 bytes: 8,298,496 target bytes plus
3,110,400 compact source bytes. Target CRC is 4004207176; source CRC is
2022052628. Source tail/MV storage is not read or claimed checked.

Any post-submit uncertainty quarantines the importer and the entire producer
graph: no later readback, state-NULL, unref, explicit fd/handle close, retry,
reuse or reset. Process exit is not GPU cancellation. On normal or known-
complete cleanup, imported GPU references are released before dropping the
external sample and stopping the decoder pool. Dropping our sample before
pool shutdown avoids teardown waiting for our own lease. A stop/sync/cleanup
error is never a pass.

This proves, if the watched run passes, one paused decoded-frame producer
handoff and one fused operation into owned RAM. It does not qualify streaming
pool reuse, arbitrary crops/modifiers/colorimetry, scanout, overlays or 60fps.
It does not measure performance: CPU hashing/oracles/readbacks are diagnostic
overhead. The existing GC600 compositor stays unchanged.

Build with the pinned SDK's pkg-config CFLAGS converted from `-I` to
`-isystem`, and pass `GST_CFLAGS`/`GST_LIBS` explicitly to `make device`.
The handoff records full compiler/linker commands. Host and ARM device runners
are compiled only; guarded host tests link no GStreamer producer adapter.
