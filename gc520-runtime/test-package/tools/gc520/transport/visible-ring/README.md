# Retained native targets: offline transport foundation

This is a C library plus guarded HOST FAKE ONLY. There is no device main,
Wayland/GStreamer adapter, launcher, unit, target command or execution approval.
It is not the33-frame visible-case handoff, not a renderer integration and not60fps.
The next live adapter must independently qualify its source/event/buffer boundary.

`vr_setup` allocates/maps/initializes exactly TWO native mxsfb targets through
injected owner callbacks and imports both into ONE shared etnaviv descriptor
namespace. Exact observed GC520 customer0+13-word identity is checked once for the shared file.
Private exported storage IDs and CPU mappings must be distinct. Descriptor /
handle ownership is explicit: both target handles belong to the SAME DRM file;
separate mxsfb owner descriptors still have independent handle namespaces. No owned GPU buffer allocation or
importer mmap/CPU_PREP is used. This revision opens ONE render file, closes both persistent target handles
while it remains open, closes the shared fd ONCE, then cleans the two native
exporter owners. It removes the prior per-slot MMU-context switch variable.

`vr_prefetch(slot,index)` may acquire/validate/snapshot the next producer sample,
compute a private CPU reference, import its source fd and prepare the unchanged
CSC+CCW packet WHILE the destination is still CONSUMER. It never submits or
writes that destination. One pending source only. `vr_draw` returns EBUSY until
the actual consumer release has made that slot FREE, then performs one bounded
submit/fence, known status1, owner-WC target/guard check and source-unchanged
readback. The source import/fence/sample retires immediately after that known
job; persistent target import/owner/export/maps stay alive. `vr_commit` marks
consumer ownership before the future adapter sends a possibly uncertain commit.
`vr_release` consumes only the expected active attachment generation; a stale
or duplicate event stops new rendering. The adapter must associate each real
wl_buffer event with its current attachment; generation is not a wire field.

The library does NOT track presentation feedback or role removal. The future
adapter must enforce one unresolved presentation, timestamp/sequence association,
actual release callbacks, and role-before-release final teardown. It must never
fabricate release or call cleanup just because presentation/frame callback fired.
`vr_cleanup` refuses any CONSUMER or uncertain GPU job, and closes private source/
target namespaces before owner/export/map and pipeline finish after retirement.
Any uncertain submit/fence quarantines the ENTIRE two-target context and current
source. No retry/reset/reuse/partial cleanup occurs on that path. Known-complete
CPU/clock/readback errors stop the series but permit safe eventual cleanup.
Partial acquire is deliberately marked BEFORE calling producer.acquire so a
failed acquisition can release its partial sample/import state once.

The current bounded correctness core supports33 frames and full CPU diagnostics
for every frame. There is NO timing fast path or arbitrary count/CLI fd. It uses
a supplied immutable32-entry prediction table; the future pinned adapter must
bind the frozen native-target table, not the old smaller-owned-buffer CRCs.

Default make/check executes only a native, filename+ISA+undefined-import guarded
fake. It reads the frozen external cc6974a3 NV12 fixture and repeats it33 times
for POLICY testing only, with matching repeated fake predictions. That does not
qualify33 distinct decoded frames. Fake rendering copies the CPU oracle solely
to exercise lifecycle/readback; the underlying1774-word stream,3 relocs/BO flags
are checked against the qualified golden packet on every fake submission.

Native and ASan/UBSan tests cover33 simulated frames/two allocations, source
retirement with target import retained, prefetch while destination consumed
(including a changed sentinel proving no target overwrite), EBUSY-before-release,
all62 setup+frame callback faults and12 cleanup faults, ambiguous fence outputs,
non-success fence status, source/target/guard mismatch, the shared profile's13 feature
mutations, private storage alias, partial source acquisition, overflow and stale
release. Unknown jobs retain both target owners/imports and current source lease;
cleanup is refused without touching callbacks. LSan is disabled under ptrace.
ARM64 compilation is object-only; neither native nor ARM real device code runs.

This incorporates the source-grounded7ms Weston repaint-window constraint by
moving acquisition/import/build ahead of release. The actual client still needs
nonblocking/pumped producer readiness, presentation gates and enqueue/flush
margin tracing. Full readback here deliberately prevents a cadence claim.
No third target, overlay, master/FB/plane, parent service, camera, image or held
lemonshatter change is included.

Readback revision: vr_init additionally takes a private8302592-byte heap buffer.
vr_setup rejects overlap with all oracle/source storage and either owner map.
One memcpy snapshots the owner under existing READ sync; complete checks use
that cached snapshot. Four timestamps split the diagnostic costs. No packet or
consumer lifetime policy changes. This remains full correctness, not cadence.
