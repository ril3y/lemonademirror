# GC520 GStreamer plugin design review, 2026-12-12

**Verdict: REQUEST CHANGES before implementation against the remaining lifecycle and fallback contracts.** The direction is feasible as a prototype without a Weston fork. This is a source/design review, not a plugin, GPU, compositor or device qualification.

Reviewed the revised note with SHA256 `6f00b44a785fae0a2491df118df65912f8de258c6d220fe3f1e341c9934f28b3`. It supersedes the original `9a48d724...` during this review and already incorporates my early feedback. Credit those revisions: autovideosink's SystemMemory filter, forced Wayland unrefs, missing presentation instrumentation, timestamp resets and the third-slot ABI issue are now acknowledged. The findings below concern what remains unresolved in this revised text.

## 1. HIGH: the sink selection and fallback contracts still contradict each other (§3.1–3.2)

A Sink/Video bin is a reasonable route into autovideosink, but rank alone does not provide format-dependent fallback. GStreamer 1.26.2 checks its default `video/x-raw` filter against candidate caps before READY and actual stream negotiation. My host-only 1.26.2 caps test reproduces: DMABuf-only NV12 does not intersect that filter; adding a genuinely supported SystemMemory branch does. An explicit application video sink bypasses this selection. [Primary autodetect source](https://raw.githubusercontent.com/GStreamer/gstreamer/1.26.2/subprojects/gst-plugins-good/gst/autodetect/gstautodetect.c), [playsink source](https://raw.githubusercontent.com/GStreamer/gstreamer/1.26.2/subprojects/gst-plugins-base/gst/playback/gstplaysink.c).

The revised note requires honest SystemMemory passthrough and also says negotiation must fail unless GC520 or dmabuf import works. Choose explicitly: support existing SystemMemory inputs as such, with visible reporting of that path, or initially keep the sink opt-in and do not claim transparent autovideosink selection. Refusing an internally introduced CPU conversion is compatible with accepting an already-SystemMemory input. Advertising unsupported caps is not.

Specify forwarding of contexts, clock/sync, fullscreen/window handle and relevant GstVideoOverlay properties to the child sink. Add selection tests with ordinary SystemMemory input, supported and unsupported DMABuf caps, a READY failure, later negotiation failure and an application-specified sink. WebKit's explicit GL sink is not redirected by rank.

## 2. HIGH: a custom pool alone cannot supply the proposed consumer retirement proof (§3.3)

The note correctly recognizes forced unrefs. It still needs a concrete interface that distinguishes real compositor release, never-presented output, retained references and connection failure. A normal `GstBufferPool::release_buffer` callback cannot infer those states by itself. Stock Wayland teardown has a forced-unref path, and waylandsink can retain `last_buffer` beyond normal compositor release. [Primary Wayland buffer source](https://raw.githubusercontent.com/GStreamer/gstreamer/1.26.2/subprojects/gst-plugins-bad/gst-libs/gst/wayland/gstwlbuffer.c), [buffer-pool source](https://raw.githubusercontent.com/GStreamer/gstreamer/1.26.2/subprojects/gstreamer/gst/gstbufferpool.c).

Thus a plain converter feeding an unmodified arbitrary downstream sink is not yet shown to preserve the engine's consumer-release contract. Define a sink/bridge hook, or prove a conservative memory-lease design covering forced teardown and all memory aliases. Disconnect alone is not an engine retirement acknowledgement. Uncertain output must stay unreusable unless a separately justified teardown rule proves retirement.

Keep the engine/pool alive through outstanding callbacks; serialize engine calls without waiting under a lock that a release callback needs. Cover copied/shared buffers and parent-buffer ownership. Standard buffer copying has parent-pool retention logic, so do not assume every shallow copy is unsafe; test the actual paths. The engine's exported fd is borrowed: duplicate it for an owning GstDmaBuf allocator or use an explicit non-owning wrapper with a retained engine owner. Output metadata must describe XR24 stride 7680 and offset 64, rather than inheriting NV12 metadata.

## 3. HIGH: FLUSH/EOS and close need an executable state table (§3.6)

The monotonic private job timeline proposed in the revision is sensible. Specify how it maps missing, repeated and reset PTS while preserving downstream GstSegment timing, source timestamps and A/V sync. Engine generations are exactly `index+1`, not merely increasing; its PTS must strictly rise. See local `gc520-runtime/src/engine.c`, `gp_prefetch`.

“Drop staged source” must mean only a source not acquired by the engine. Once prepare acquired it, only the engine retires its producer lease; a flush racing draw cannot unref it independently. There is no public cancel-prepare API. Decide whether pending preparation is completed safely, retired by checked close, or requires a reviewed API extension.

The revised EOS ordering avoids the last-buffer deadlock, but `require_eos` is not a separate public finish operation. `close` calls producer.finish with the engine's EOS state; that state is set only when a producer pull returns `LUMENOS_GC520_EOS`. Specify how a pad EOS causes that final pull without acquiring another lease. Send EOS downstream without waiting for its retained last frame. [Primary waylandsink source](https://raw.githubusercontent.com/GStreamer/gstreamer/1.26.2/subprojects/gst-plugins-bad/ext/wayland/gstwaylandsink.c).

Distinguish retryable consumer-held EBUSY from permanent GPU quarantine. The latter does not become safe on the next Wayland release. A cleanup error after `cleanup_called` is set is not an ordinary retry either. Replace “Never leak” with bounded, explicit retention/quarantine policy: uncertainty can require keeping ownership rather than freeing it. Test seek between prepare/draw/consume, EOS with last frame retained, pool replacement, disconnect, late callbacks and cancellation during fence wait. Bound retired contexts and decoder/output pools across loops.

## 4. MEDIUM: keep two slots initially; three requires a separate engine contract (§3.5)

The revised note correctly treats this as an ABI change. Besides `GP_SLOTS`, `api.c` has `owner[2]` and `slot>=2` checks, and setup overlap/identity checks must cover all pairs. Existing ABI-1 callers schedule modulo two. Use a versioned configuration/API or a new ABI; test old callers rather than silently changing their schedule. One additional 8.3 MB output is not the complete peak CMA cost: include decoder pools, pool turnover, retained last frames, multiple clients and quarantined contexts. The reported CMA128 EBUSY makes this a qualification requirement, not proof that three slots helps.

## 5. MEDIUM: rotation is plausible; ZERO_COPY needs actual surface feedback (§3.4, §4)

The 1.26.2 window helper maps the orientation method into `wl_surface_set_buffer_transform` on the video surface. The proposed physical-orientation output is consistent with the existing player approach, but verify direction, dimensions and pixels on the actual output. Reset the transform when falling back to unrotated portrait input. Fullscreen being requested is not proof that the compositor granted the intended layout. [Primary window source](https://raw.githubusercontent.com/GStreamer/gstreamer/1.26.2/subprojects/gst-plugins-bad/gst-libs/gst/wayland/gstwlwindow.c).

The revision correctly adds sink-side presentation instrumentation: stock waylandsink does not collect it. ZERO_COPY concerns that buffer's presentation, not the entire GPU being idle. An overlay does not universally force composition; actual plane assignment and feedback decide. Measure missed vblanks, presentation timing and feedback for the same surface, rather than using throughput or `top` as proof. Preserve the reported distinction between 1404 presented frames and 21 missed vblanks; this is not strict uninterrupted 60 fps evidence.

## 6. MEDIUM: caps-only routing and an acquire fence are not sufficient contracts (§3.2, §4–5)

Keep per-buffer validation even after caps negotiation: memory layout, fd/storage identity, offsets, pitches, crop and lease cannot all be established from caps. Define ALLOCATION negotiation and the first-sample refusal path; never push untouched NV12 under negotiated XR24 caps. Preserve frame rate and pixel aspect ratio, and clear orientation metadata consumed by conversion. BT.709-to-BT.601 normalization must convert matrix/range, not merely retag the VUI.

Current ABI 1 waits for completion and exports no acquire fence. GStreamer 1.26.2's selected Wayland sink path does not provide the proposed drm-syncobj handoff simply because a compositor may support that protocol. Async submission needs a separately reviewed engine fence export, sink protocol integration and precise acquire/release ownership. Keep synchronous draw for the initial prototype.

## 7. Enable policy and prototype order

A root-controlled global enable marker can be a reasonable library policy for normal Wayland clients; a player-specific Weston session receipt is not automatically appropriate for a converter. Removing it does not remove GPU identity/profile checks, source validation, normal device permissions or uncertain-state handling. Plugin registration and autovideosink READY probing should not allocate GPU resources merely to advertise availability. Define multi-client admission and the effect of disabling the marker while frames remain owned.

Start with an explicitly selected two-slot pipeline and deterministic lifetime/flush tests. Add sink-side release/presentation observation, then negotiate genuine passthrough and test plain playbin selection. Follow with loop/caps-change/CMA stress and WebKit investigation. Default rank/enablement and a third slot come after those results. No implementation or graphics-stack activation was performed in this review.

## Evidence

The companion evidence directory contains the reviewed note, eight hash-pinned GStreamer 1.26.2 primary source files and provenance JSON, plus a three-case host-only caps-intersection probe and its results. It loaded only the host GStreamer core with plugin discovery disabled; no GPU, decoder, Wayland display or device was opened. Local engine source identities are recorded separately. This review neither executes nor qualifies the future plugin or reported hardware paths.
