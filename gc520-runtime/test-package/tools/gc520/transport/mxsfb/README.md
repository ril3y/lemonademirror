# Private mxsfb-native DMA destination, RAM only

This isolated opt-in one-shot tests a NEW private dumb buffer from the actual
mxsfb primary node as a foreign etnaviv destination. It never registers a
framebuffer, gets/sets planes, flips, modesets, leases or requests/drops DRM
master. The existing compositor must remain the active owner throughout. It
opens card1 for private allocation/export; it does not import or map the
compositor's current buffers. Native DMA allocation is contiguous in the
owner's DMA address space; physical CMA backing is platform-dependent.

The fixed request is1920x1081,32bpp,pitch7680. Staged6.18.60 DMA-helper source
returns logical size8,302,080 but page-rounds the GEM/DMA-BUF to8,302,592.
These are separate gates, and all returned allocation fields are reported.
This source describes the staged tree, not exact provenance of the running
legacy dirty kernel; actual return values and hardware readback must qualify it.
The active1920x1080 image starts at byte64. Leading64 and trailing8,128 bytes
are guards. The extra row preserves the already-qualified packet's target
address/pitch/geometry without preclaiming framebuffer acceptance or scanout.

Owner card1 must identify as mxsfb-drm and advertise dumb allocation. It creates
one private handle, exports that exact handle, queries its real extent, obtains
MAP_DUMB offset and maps through the OWNER DRM fd. It initializes the whole
WC mapping under DMA-BUF WRITE start/end and a CPU system-ordering barrier.
The staged generic DRM exporter has no CPU begin/end hooks; successful SYNC
calls alone do not prove cache maintenance. The DMA/WC allocation+mapping
contract, fences and actual owner-side readback are the evidence needed here.

The GPU allocates only ONE cached owned source, initialized with the previously
qualified full-size NV12 pattern under ETNA CPU_PREP/FINI. It imports the owner's
exported DMA-BUF as the destination. It never GEM_NEWs, maps or CPU_PREPs that
imported destination in etnaviv. One unchanged1774-word/120-band CSC+CCW packet,
sorted relocs/presumed0/implicit sync, is submitted once. The customer0 and all
13 effective feature words remain exact. No new blend/scaler/format operation.

After finite fence wait and SYNC_IOC_FILE_INFO status1, OWNER-map readback checks
all8,302,592 target bytes (including guards), with READ start/end and system
ordering. The source's complete8,298,496 bytes are also checked under cached
CPU_PREP/FINI. Total16,601,088 bytes, no tolerance. These CPU diagnostics are not
performance data. Source is synthetic owned NV12, not a decoded producer.

Uncertain submit/fence/in-flight clock quarantines render fd/source/import,
owner fd/handle/export/mapping together. No readback, unmap, close, destroy,
reuse, retry or reset follows. Known-complete or pre-submit failures may clean
up. Successful cleanup retires the GPU namespace before exporter references.
Process/watchdog exit is not GPU cancellation. No allocation fallback or size
relaxation. A failed private allocation is not a foreign-import limitation.

Default make/check builds/runs ONLY a guarded native fake. It tests namespace,
cache-epoch/lifetime/fault discipline; mock rendering copies the CPU prediction,
so it is not independent arithmetic evidence. Full C target bytes must match
the frozen Python reference, and the shared C JSON serializer is checked with
an explicitly synthetic result. Explicit make device only compiles/links;
never execute a device ELF, even --help, as part of a host check.

The separate handoff manifest defines any reviewed watched/tone-first run.
Only the new ELF is staged, no source/target raw reference. No display/profile/
image readiness promotion follows. Native target write/readback comes before
framebuffer registration, presentation/consumer retirement, overlays and a
sustained60Hz panel test.
