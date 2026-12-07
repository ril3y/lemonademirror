# Visible cadence proposal: separate333-frame device client

OFFLINE compile/review only. Do not execute any resulting adapter or launcher on
this host, including native ISA/help/binfmt. Fresh explicit visible-run decision,
physically watching, alert and reviewed owner binding are required on the Mirror.

Two native targets in one render namespace, same decoded32-AU corpus repeated,
333 source leases/submissions/presentations: warmup0..31, measured32..331 (300),
final diagnostic332. Targets are CPU-mapped once at setup. Only0/332 CPU-map
source and read source/native-target bytes, hash/reference/
CRC/compare/guards. All other frames explicitly record diagnostic=false, pixel_
match/source_unchanged=false, CRCs0 and diagnostic clocks0. They are unchecked,
not magically pixel-proven. Prior full33-frame proof is separate evidence.

The source bridge pulls with timeout0. EAGAIN occurs only before any sample/fd/
lease; a genuine source error is not reinterpreted as not-ready. After initial
startup the pipeline-state query also has timeout0. No measured source CPU mmap,
snapshot, SHA/CRC/reference or owner readback. One finite pipeline receives333
coded AUs (about8.1MB ordinary heap, no new CMA pool request per frame). Explicit
metadata, PTS, format/modifier/crop/pitch/BT601 limited and storage-alias gates remain.
Implicit sync and the original bounded500ms known-fence proof remain unchanged.

Immediately after each flushed commit the client attempts next-source prefetch,
imports and builds the packet while the alternate target may still be CONSUMER.
Not-ready source acquisition pumps Wayland in <=1ms slices within a2s acquisition
wait; no busy spin and no GPU retry. Submission waits the target's ACTUAL release.
No third slot. Known GPU fence retires the source lease, independently of scanout
retirement. Every unresolved GPU/consumer lifetime keeps backing resources.

Per-frame acquisition start/attempts, source-ready, submit/fence/source-retired,
commit/flush, hardware presentation/receive, actual release/reused-release and
advisory deadline margins are recorded. The7ms repaint-window assumption is
source-derived; enqueue/flush is NOT server receipt/processing proof. Negative
advisory margins are data, while actual hardware timestamps/sequences decide
cadence. CLOCK_MONOTONIC and all15 presentation-kind bits are required.

Saved checker requires300 ZERO_COPY hardware presentations,299 consecutive
vblank-sequence increments, every interval in0.9..1.1*nominal16.667ms, mean within
1%, no discarded/missing frames, source/target lifetime counters and endpoints
exact. Warmup/final diagnostics are excluded. Output is a measured-cadence
criterion, NOT external kernel/owner/observer qualification or UI-overlay proof.
This is a short finite all-IDR test, not a long soak/network/media benchmark.

Payload30s, independent35s /run-only stopper, service40s, kill grace10s. This
conservatively covers the previous slower warmup envelope; normal warmup1..31
also use the fast path. A watchdog cannot prove a queued GPU job is cancelled.
No retry/reset/kernel-clock change/converter/GL fallback or parent control.
Fresh plain environment; verbose Gst debug is absent in the measured client.
The existing source clip remains40f778de at its prior compiled path.

Current UI evidence has Cog in USER lumenos-cog-dev.service, not the old Cog20686
in the system kiosk cgroup. Read-only owner context must be refreshed and pinned
at preflight, user must coordinate a pause in edits/restarts, and ANY generation/
config/service failure during the run is external STOP. Existing camera/debug
workloads are recorded, never touched by this client. Closing only our roles
uses kiosk-shell successor selection; no systemctl parent restart is a restore.
Hold backing/proxies until actual releases, then final sync and private cleanup.
User must confirm responsive original UI afterward.

Recurring setup CMA893-page failure remains an external warning/finding. Source
logs establish successful vb2 allocations but not the exact kernel caller/fallback.
If cadence passes, report the raw cadence result SEPARATELY from clean-kernel/full
qualification, which remains STOP on any new CMA/GPU/MMU/reset error. No third
target, pool reduction, allocator override or live kernel/CMA edit in this proposal.
