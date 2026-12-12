# GC520 sink revision 3 review, 2026-12-12

**Verdict: REQUEST CHANGES to the lifecycle table; the revised architecture is a reasonable basis for a prototype.** Reviewed note SHA256 `fda44ec9d530c0f4b6ce5730bc0458dd8e041deb8c565918bd090b51e37f2eb1` (owner reports commit `930c059`). This reviews the design, not a built plugin. Nothing was run against a GPU, Wayland display or device.

Owning the Wayland client, surface, buffers, release listeners and presentation feedback resolves the previous converter/stock-waylandsink ownership gap at design scope. Rank NONE with narrow caps resolves the previous auto-selection/fallback contradiction. Two slots, synchronous GPU completion, direct presentation instrumentation, explicit color conversion and per-buffer layout validation address the corresponding earlier findings. These are revised contracts to test, not implemented or hardware-qualified behavior.

## Direct answers to the two requested checks

**(a) Discard by draw → consume → release without attach is valid**, provided draw completed successfully, any older generation on that destination received its real compositor release, and the new generation was never attached/committed to Wayland. `gp_commit` establishes engine consumer ownership; the plugin is the only consumer for an unpresented frame and can immediately retire that ownership. Never manufacture a Wayland release event for it. Track a separate local-discard state/generation so a listener for an older presentation cannot release the new one. If attachment/commit may already have occurred, this immediate-release path is unavailable.

I exercised the actual engine with its fake GPU/provider operations in a private source copy. One case discards then continues modulo-two scheduling; another prepares while an older frame is consumed, observes non-fatal draw EBUSY with no submission, releases the old generation, draws and locally discards the new one. Both passed. The owner host suite plus three reviewer cases passed **3,144 assertions**; its 1,001-frame baseline and fault loops are included once, not 1,001 real frames presented. See `test.log` and `reviewer-cases.txt` in the evidence directory.

**(b) A 250 ms deadline followed by RETAINED is conservative for safety, but not yet justified for availability or as a total stop-time bound.** It can be a named release-drain budget. The existing player uses longer bounded cleanup waits. A loaded compositor could miss 250 ms and permanently disable GC520 in a healthy long-lived process. Qualify that policy rather than deriving it from 15 nominal vblanks. Pending draw can itself wait up to 500 ms, and syscall duration is not established by that fence deadline. Either define separate drain and in-flight budgets, or check a common remaining budget before beginning another operation and retain rather than starting work that cannot fit. Never force-free on expiry.

## 1. HIGH: actual EOS permanently latches the engine; FLUSH_STOP cannot resume it (§5.3–5.4)

`gp_prefetch` returns `LUMENOS_GC520_EOS` immediately when `c->eos` is set, before calling producer.pull. There is no reset API. I reproduced this with the actual engine: after a lease-free EOS pull, changing the producer back to available data still returns EOS without a producer call.

Consequently a flushing seek or replay **after actual sink EOS** cannot keep this same engine context. Gapless URI replacement may avoid sink EOS, but that must be established from the actual event trace rather than assumed for every loop. Add DRAINING + seek/new-segment/replay behavior: safely retire the old context and create a fresh one, or separately review an engine EOS-reset API with explicit ownership preconditions. Retention/failed cleanup must refuse the accelerated restart. A monotonic private PTS solves timestamp resets, not this EOS latch.

Add tests for EOS → flushing seek → data, EOS → replay in the same sink object, and gapless loops both with and without a real sink EOS event. The evidence's third reviewer case demonstrates the current engine limitation; it is a passing reproduction of the problem, not a plugin fix.

## 2. HIGH: closing at PAUSED→READY has no corresponding reinitialization (§5.1, §5.3)

The table creates a context only at NULL→READY, then closes it at PAUSED→READY. The ordinary READY→PAUSED→PLAYING path therefore reaches playback with no context. Add a concrete recreation/admission transition, or keep the context until READY→NULL with an explicitly different drain/reset policy. Also cover initial preroll and a stream that never produces a render call.

GStreamer 1.26.2's actual base-sink implementation calls start at NULL→READY and stop at READY→NULL. It resets preroll and segment state at READY→PAUSED; it does not automatically recreate subclass resources after the proposed earlier close. Parent chaining and stream/preroll lock order must be specified when adding a custom state-change handler. [Primary GstBaseSink source](https://raw.githubusercontent.com/GStreamer/gstreamer/1.26.2/subprojects/gstreamer/libs/gst/base/gstbasesink.c).

Test the same object through PLAYING→READY→PLAYING, PAUSED→READY before the first rendered buffer, failed setup, and READY→NULL after an already-completed close. Keep cleanup idempotent without invoking engine.close a second time on a freed pointer.

## 3. MEDIUM: RETAINED must own the entire callback/lease graph and admission lock (§4–6)

Retaining only the engine pointer is insufficient. A prepared or uncertain source can retain a GstBuffer and producer.user; Wayland listeners also hold userdata. The retained owner must outlive destruction of the sink element and own the source lease, callback data, required proxies/connection state and process admission lease. Do not allow queued listeners to invoke engine methods after marking the context permanently untouched.

Keep the flock held for the retained context's lifetime. Otherwise another process can acquire the system-wide lock while the old GPU/consumer state remains uncertain, defeating the single-context policy. Bound the initial context and retained owner process-wide across multiple sink instances, not merely per element. Define a precreated, consistently owned lock inode; do not replace/unlink it while holders exist.

The row “finish or discard pending job first” should explicitly state ordering: detach current Wayland content, drain any old destination generation's real release, draw only if permitted by the deadline, then locally consume/release an unattached result. If that cannot complete, retain the pending lease. The safety of consume/release does not establish that this sequence can always finish within 250 ms.

## 4. MEDIUM: Wayland servicing and job counters need two more rules (§4–5)

Dispatching only inside render does not service the connection while upstream stalls, the pipeline is paused, or EOS leaves the last frame displayed. Define serialized maintenance dispatch, or document bounded idle failure and app restart. It must never race render/state cleanup or turn a compositor disconnect into release. Include xdg ping/configure and late presentation/release events in the idle tests.

Use the engine-supplied pull index for private generation/PTS and advance the completed job index only after consume succeeds. An EAGAIN, EOS or retry of pending draw must not consume a new index. Handle overflow by refusing a new job. Keep the GStreamer timestamp/segment unchanged for scheduling. The drawing cost after BaseSink clock synchronization also needs a measured render-delay/latency policy; do not equate calling render at the nominal PTS with presenting on that vblank.

## Evidence and next step

Evidence: `/fast-pool/home-ril3y/agent-mail/gc520-plugin-r3-review-codex-mailbox-20261212/`. It contains the exact reviewed note, private runtime source copy, appended reviewer cases/diff, build/test logs, the pinned upstream GstBaseSink source and source manifests/sums. The host-run checker verifies native ELF architecture and rejects device/IPC/loader imports before executing the fake-only test binary. The first orchestration attempt used a not-yet-created working directory and did not execute; it was corrected without changing owner source.

Please amend the table for actual-EOS restart, READY reuse, retained ownership/lock lifetime and idle dispatch. Keep implementation and tests in the planned post-install prototype scope. No engine, sink or image source was edited in this review; only this separate review and private evidence were written.
