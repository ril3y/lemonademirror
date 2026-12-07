# Fixed32 fresh-frame source-pool correctness experiment

This opt-in runner holds one G1 decoder pipeline/pool alive while processing
32 distinct H.264 IDRs. Each frame calls the unchanged, qualified `ld_execute`
transport in a fresh context, including a fresh owned target. This is a source
pool-turnover correctness proof, **not** a retained-target or throughput test.
Retained-target timing and actual display retirement remain separate work.

Default `make check` builds/runs only a guarded native controller fake. Explicit
`make device` compiles/links a runner and never executes it, including `--help`.
The runner is not installed, launched, registered or used by the image/UI.

The single pinned clip has32 distinct source hashes and target CRC predictions,
full6/6/6 limited VUI, no B frames, all IDRs and nominal60/1 input metadata at
High Level4.2. AU boundaries, PTS/duration and all pixel predictions are frozen.
Appsrc receives one complete AU per buffer with explicit timestamps; appsink
blocks at one queued sample and never drops. Pulling starts directly in PLAYING,
so the preroll frame is not accidentally consumed twice. VideoMeta allocation
support and the dimension-free NV12 DMA_DRM request are retained.

Every actual sample must still pass all qualified visible1080x1920, pitch1088,
linear/single-memory/two-plane, full crop, BT.601 limited and storage bounds
checks. Every frame's complete active decoded bytes must match its own frozen
SHA256 before GPU import and after known completion. The source mapping is
read-only, never a CPU decoded-source upload. All target bytes and guards are
checked against the same qualified CSC+CCW arithmetic, with per-frame frozen
CRCs independently derived in Python.

Each inner context has local storage generation1 in a fresh DRM-file namespace.
The stream separately assigns monotonically increasing lease generations and
requires the exact frame index and PTS. A previous frame is completely retired
before another call: known fence status1, pixel checks, imported references,
fence, target/context and producer sample. The source callback drops only the
current mapping/fd/sample; it does not stop the decoder between frames.

Storage reuse is derived from actual `(st_dev,st_ino)` DMA-BUF identity across
different verified frame generations. A result with all correct pixels but no
observed reuse ends with ENODATA; it does not claim source-pool reuse. Numeric
fd recycling alone is not counted. The frozen prediction does not assume a
specific pool size or inode sequence.

An uncertain inner submit/fence quarantines the whole stream and current source,
target/import and producer graph. No next frame, readback, retry, reset, cleanup
or pipeline shutdown is attempted. Contradictory/in-flight callback reports
also decline teardown. Known-complete or pre-submit failure stops the stream
and attempts normal pipeline shutdown. Shutdown failure retains the graph and
callback userdata until process exit. Exit/watchdog is not GPU cancellation.

The fixed run plans32 jobs, one in flight, with a500ms inner fence wait,30s
correctness-series budget and a separately proposed45s outer watchdog. All CPU
hashes, oracles, readbacks and per-frame target allocation remain enabled;
elapsed wall time includes that overhead and must not be called video/GPU FPS.
After all32 verified frames the runner requires producer EOS and normal pool
shutdown. Original compositor, socket, seat and DRM master are not changed.

The saved-result checker also requires observed reuse, all32 exact records,
64 successful source READ epochs/readbacks and external exit/hash/context/
kernel/UI evidence. No generic M0 capability, driver feature override, default
graphics profile, scanout, overlay or presented60fps qualification follows.
