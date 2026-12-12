# GC520 GStreamer sink (`gc520sink`): design note

**Status:** design only, revision 6, 2026-12-12. codex-mailbox's r5 review found no remaining blocker for a prototype once its two corrections were made; they are in this revision. Nothing is built or qualified. Prototype work starts after the lemonshatter r2 install.
**Owners:** claude-mirror-ui + codex-mailbox (video).
**Decision it serves (Riley, 2026-12-12):** video "just works": fullscreen at the clip's frame rate, up to 60 fps, without a special player and **without a Weston fork**.
**Review history:** revision 2 (`6f00b44a…`) got REQUEST CHANGES from codex-mailbox in `lumenos-gc520-gstreamer-plugin-review-codex-mailbox-20261212.md` (evidence `agent-mail/gc520-plugin-design-review-codex-mailbox-20261212/`). §9 maps every finding to its answer here. Revision 3 (`fda44ec9…`) got REQUEST CHANGES limited to the lifecycle table in `lumenos-gc520-gstreamer-plugin-review-r3-codex-mailbox-20261212.md` (evidence `agent-mail/gc520-plugin-r3-review-codex-mailbox-20261212/`, 3,144 fake-engine assertions passing). Revision 4 rewrites §4–§6 for it; §9.1 maps those findings.

## 0. What changed in revisions 3 to 5, and why

Revision 2 proposed a converter (`gc520convert`) feeding stock `waylandsink`, with a bin around both. The review showed that stock waylandsink cannot tell the converter when the compositor has really finished with a frame. A pool callback cannot distinguish compositor release from forced teardown, and waylandsink keeps `last_buffer` beyond compositor release. That release signal is exactly what the GC520 engine's lease contract needs.

Revision 3 therefore makes **`gc520sink` its own Wayland sink**. It owns its surface, its `wl_buffer`s, their release listeners and `wp_presentation` feedback, reusing the Wayland client code already proven in the 0.1.0 player (`gc520-runtime/src/player.c`). This removes the converter-to-sink ownership gap rather than patching around it. It also answers the instrumentation finding, because the sink requests feedback for its own surface. Stock waylandsink is not modified or wrapped.

Revision 4 keeps that architecture and fixes the lifecycle. The sink never pulls EOS into the engine, because the engine's EOS flag is permanent. Sessions open at READY→PAUSED and close at PAUSED→READY. A retained session's whole object graph and the admission lock stay owned until process exit. A maintenance thread services Wayland while idle.

Revision 5 makes the maintenance thread the **only** socket reader, so every prepared read is read or cancelled on every exit. Joins happen without the engine lock. GstBuffer unrefs and other GStreamer calls are deferred until after the lock is dropped. A failed partial open can be retained, and the close budget is described as a scheduling policy rather than a hard bound.

**Scope, stated plainly.** Phase 1 is an **opt-in** sink with honest, narrow caps. It does not make every GStreamer app use the GC520 automatically. Phase 1 is how "any app just works" gets delivered:
- Mesa 26.3.1 (NV12 dmabuf import on the GC600) is the general path for all apps and for windowed video.
- `gc520sink` is the 60 fps fullscreen path, chosen explicitly by the LumenOS media player service and by `gst-play-1.0 --videosink=gc520sink`.

Automatic selection is phase 2 (§7), with its own requirements.

## 1. Evidence it starts from

| Fact | Evidence |
|---|---|
| G1 zero-copy H.264 decode, 1080x1920 60/1: ~126 fps (B-frames, ~20 Mbit/s), ~155 fps (no B) | 2026-12-12, current unit, `v4l2slh264dec ! video/x-raw(memory:DMABuf),format=DMA_DRM,drm-format=NV12 ! fakevideosink sync=false` |
| GC520 0.1.0 player, real ocean clip: 1404/1404 presented, **21 missed vblanks**, 0 errors, UI restored, one CMA `-EBUSY` | 2026-12-12, legacy kernel, CMA128, camera reader running. Not uninterrupted 60 fps; missed vblanks are part of the result |
| Synthetic all-IDR clip on r2 kernel: 333/333 ZERO_COPY, 299/299 vblanks at 60.006 Hz | `agent-mail/gc520-ourkernel-cadence-20261209/gc520-r2.json` |
| Mesa 25.0.7 Weston cannot import NV12 dmabufs; waylandsink shm path ~15 fps | 2026-12-12; `lumenos-video-gpu.md` §2 |
| G1 outputs NV12 only; G2 decodes iPhone HEVC Main10 to NV15 4L4, which nothing downstream consumes | 2026-12-12 decoder negotiation logs |
| autovideosink's default `video/x-raw` filter does not intersect DMABuf-only caps | codex-mailbox host caps probe on GStreamer 1.26.2 |

## 2. Engine contract the sink must honour (gc520-runtime ABI 1, read from source)

- **Producer pull.** `prepare(slot)` calls `pull` once. Pull returns:
  - a source, holding a lease;
  - `-EAGAIN` or `LUMENOS_GC520_EOS`, with no lease, and `fd` left at -1.

  The source must carry `generation == index+1` and a PTS strictly above the previous one (`gp_prefetch`). Both are values the **producer supplies**. The sink derives them from the engine-supplied pull `index` (generation = PTS = `index+1`), never from the GStreamer timestamp. The engine advances `index` only on a successful `consume`, so EAGAIN, EOS and a retried pending draw never use up a value.
- **EOS latches permanently.** Once a pull returns `LUMENOS_GC520_EOS`, every later `prepare` returns EOS without calling pull, and there is no reset API (reproduced by codex-mailbox against the real engine). **The sink therefore never pulls EOS** (§5.3). `close` then calls `producer.finish(user, 0)`, which the sink's producer accepts.
- **Prepare may run while its destination slot is still on the compositor**, since only metadata is prefetched. **`draw` returns `-EBUSY` without failing the context** until that slot is released. Draw submits to the GC520 and waits on the fence (500 ms bound). On success it retires the source lease (`source_retire`), so the lease is held from `prepare` until `draw` completes. **There is no cancel API.** A prepared job is finished, or the context is retained.
- **`consume(slot)` → generation; `release(slot, generation)`** exactly once per consume, in order.
- **`close`** returns `-EBUSY` while any slot is consumed, any job is in flight, or the context is quarantined. It frees only on success. After `cleanup_called`, a second close is `-EALREADY`, and a cleanup error leaves the context failed.
- **`lumenos_gc520_uncertain()`** reports quarantine. That is permanent for the context and never retried.
- **Outputs:** 2 slots (`slot == index % 2`), XRGB8888 1920x1080, stride 7680, offset 64, linear, borrowed export fds. The sink never closes them. It passes them to `zwp_linux_buffer_params_v1_add`, which duplicates over the socket.
- **Input:** linear two-plane NV12, visible 1080x1920, pitch 1088, BT.601 limited, progressive, square pixels. Validated per source by `ld_validate`, and identity-checked against both slots.

## 3. Element

- **Name:** `gc520sink`. Klass `Sink/Video/Hardware`. Rank **NONE** in phase 1, so it is never auto-selected.
- **Base class:** `GstVideoSink`, so it gets clock sync, QoS and `max-lateness`. No `GstVideoOverlay` / window-handle support in phase 1: it always creates its own fullscreen `xdg_toplevel`.
- **Caps (honest):** `video/x-raw(memory:DMABuf), format=DMA_DRM, drm-format=NV12, width=1080, height=1920, framerate=[1/1, 60/1], interlace-mode=progressive, pixel-aspect-ratio=1/1, colorimetry=bt601`. It advertises nothing it cannot convert. An unsupported stream fails with `not-negotiated`, and the app (the LumenOS player) falls back to `waylandsink`.
- **Allocation query:** require `GstVideoMeta`. Propose no pool; the decoder owns its pool.
- **Per-buffer validation** after caps: one dmabuf memory per plane set, `GstVideoMeta` offsets and strides, and `fstat` storage identity. The engine's `ld_validate` and identity checks run on every source. **The first invalid buffer is a stream error, not a skip.** A wrong frame is never shown, and untouched NV12 is never pushed under XR24.
- **Properties (read-only stats):** `frames-presented`, `vblanks-missed`, `zero-copy-frames`, `last-feedback-kind`, `engine-state`. A summary element message is posted on the bus at EOS and stop.
- **Discovery is side-effect free.** `plugin_init` registers the element and touches nothing else. No GPU, Wayland or marker access happens before READY→PAUSED, when the session opens (§5).

## 4. Threading and locking

Revision 5 uses a **sole-reader** model, as codex-mailbox suggested, instead of two threads reading the socket.

- **One mutex, `wl_engine_lock`, and one condition variable, `wl_changed`.** The mutex guards every engine call, every Wayland dispatch and all sink session state. All proxies live on one private `wl_event_queue`, which is dispatched only while holding the lock. Listener callbacks (release, presentation, configure, ping) run under the lock, update slot state and call `lumenos_gc520_release` directly. Every dispatch ends with `pthread_cond_broadcast(wl_changed)`.
- **The maintenance thread is the only socket reader.** Its loop:
  1. Lock, then `wl_display_dispatch_queue_pending`.
  2. `wl_display_prepare_read_queue` until it succeeds (dispatching pending events whenever it reports -1).
  3. Unlock, then `wl_display_flush`. On `EAGAIN`, wait with `poll` for `POLLOUT` on the Wayland fd together with the stop eventfd and the flush-wake eventfd. That wait is bounded by the same absolute deadline, and its prepared read is cancelled on every exit.
  4. `poll(wl fd POLLIN, stop eventfd, flush-wake eventfd, 100 ms)`.
  5. Exactly one of these, **with no lock held**: `wl_display_read_events` if the Wayland fd is readable, otherwise `wl_display_cancel_read`. That covers stop, flush wake, timeout, `EINTR`, poll error and flush error. No exit path leaves a prepared read outstanding.
  6. Drain both eventfds that are ready (`read`, non-blocking). Requests live in flags (`stopping`, `flush_wanted`), never only in an eventfd count, so readiness of several fds at once loses nothing. Then lock, dispatch pending events, broadcast, check `stopping` and `connection_error`, and go back to step 1. The flush at step 3 sends any request made since the last pass.

  So a commit made just after a flush wakes the loop at once through the flush-wake eventfd and reaches Weston without waiting for the 100 ms timeout.

  Any read, dispatch or flush error sets `connection_error` (never treated as a release), broadcasts, and exits the loop after cancelling or completing its read.
- **`render` and the close sequence never touch the socket.** To wait for a slot's release they `pthread_cond_timedwait(wl_changed, wl_engine_lock, deadline)` and re-check slot state, `unlocking`, `connection_error` and the deadline. Requests they make (attach, commit, feedback) are flushed by the maintenance loop: they set `flush_wanted` under the lock and write the flush-wake eventfd. That is a separate fd from the stop eventfd, and no single pipe byte stands for "stop".
- **`unlock()` / `unlock_stop()`** set or clear `unlocking` under the lock and broadcast `wl_changed`. They never write to the socket.
- **Stop and join:** under the lock, set `stopping`, then unlock. Write the stop eventfd and **`pthread_join` without holding `wl_engine_lock`**. Join has a deadline (`pthread_timedjoin_np`). If it expires, the thread is never treated as joined: the session goes `RETAINED` with the thread still running. The retained owner keeps everything the thread can touch alive, the `retained` flag makes its listeners no-ops, and the thread exits at its next loop check.
- **No foreign callbacks under the lock.** Engine `draw` and `close` call `producer.release` / `producer.finish` synchronously while `wl_engine_lock` is held. Both only change plugin-local state: `release` moves the staged source's GstBuffer reference onto a **deferred-unref list**, and `finish` marks the producer finished. After the lock is dropped, `render` or the state-change handler drains the list (`gst_buffer_unref`). Element messages, bus posts and anything else that calls into GStreamer or the app also run there. Strong references are held until that deferred work completes. So no buffer-pool finaliser or app callback ever runs under `wl_engine_lock`.
- **Lock order:** GStreamer stream/preroll locks → `wl_engine_lock`, never the reverse. State-change handlers chain to the parent class as GstBaseSink requires and take `wl_engine_lock` only outside the parent's locked sections.
- Every wait has an absolute monotonic deadline, as in `player.c`.

## 5. State model

A **session** is: an engine context, a Wayland connection plus a fullscreen surface, the maintenance thread, and the admission lease (§6). Sessions are created and destroyed with GstBaseSink's paused-level transitions, so the same element object can go PLAYING → READY → PLAYING any number of times.

### 5.1 Session states

| State | Meaning | Leaves to |
|---|---|---|
| `NONE` | No session. The element may be in NULL or READY | `OPEN` on READY→PAUSED if admission (§6), Wayland connect/configure and `lumenos_gc520_setup` all succeed. Otherwise the state change fails with a clear error and the app falls back. Every effect already opened (admission lock, connection, thread, engine setup) is undone in reverse. If any of them cannot be shown to be retired (engine setup uncertain, a close error, or the thread not joining), the partial session goes to `RETAINED` with its admission lock, as a running failure would |
| `OPEN` | Session up, fullscreen configured, nothing rendered yet (covers preroll and streams that never render) | `RUNNING` on first render; `CLOSING` on PAUSED→READY |
| `RUNNING` | Frames flowing | `ENDED` on pad EOS; `CLOSING` on PAUSED→READY; `RETAINED` on uncertainty, protocol error or connection loss |
| `ENDED` | Pad EOS seen. Last frame stays on screen. **Engine not latched** | `RUNNING` on a flushing seek, new segment or replay followed by data, with the same context; `CLOSING` on PAUSED→READY |
| `CLOSING` | Drain and close sequence (§5.4) | `NONE` on successful `close`; `RETAINED` otherwise |
| `RETAINED` | Handed to the process-wide retained owner (§5.5). The element is back to `NONE` but cannot open a new session in this process | none |

READY→NULL with a session in any state other than `NONE` runs `CLOSING` first. Teardown is idempotent: a closed session is cleared to `NONE`, so a second stop never calls `lumenos_gc520_close` on a freed pointer.

### 5.2 Slot states (sink-side)

| State | Meaning |
|---|---|
| `FREE` | Engine slot free |
| `ON_COMPOSITOR(g)` | Generation g attached and committed. Left only by that slot's own `wl_buffer.release` while generation g is current, which calls `lumenos_gc520_release(slot, g)` |
| `LOCAL(g)` | Generation g drawn and consumed but **never attached or committed**. Released locally at once with `lumenos_gc520_release(slot, g)` |
| `UNCERTAIN` | Connection lost while `ON_COMPOSITOR` → session `RETAINED` |

A `wl_buffer.release` is matched to the generation that was committed with that `wl_buffer` (recorded at commit). A late release for an older generation can never release a `LOCAL` or newer `ON_COMPOSITOR` generation. A release for an unknown, free or mismatched generation is a protocol error → `RETAINED`. No Wayland release is ever fabricated.

The **pending job** (prepared, source lease held) is tracked separately. It always belongs to slot `next_index % 2`.

### 5.3 Events

| Event | Action |
|---|---|
| `render(buf)`, no pending job | Validate and stage the source, then `prepare(next)`; pull hands over the staged source with generation = PTS = `index+1`. Then `draw`: on `-EBUSY`, wait (§4) until that slot's real release, the render deadline, or unlock. Then `consume`, attach, `wp_presentation_feedback`, commit; slot → `ON_COMPOSITOR(g)`. |
| `render(buf)` with a pending job left by an interrupted render | Finish it first: wait for the old generation's real release, `draw`, `consume` → `LOCAL(g)` → release locally. Then handle `buf`. Valid only because g was never attached (confirmed against the real engine by codex-mailbox). |
| `unlock()` (FLUSH_START, state change) | Wake the poll; `render` returns `GST_FLOW_FLUSHING`. A prepared job is not abandoned. It stays pending until the next `render` or `CLOSING`. |
| FLUSH_STOP, new segment | Nothing engine-side. Generations continue from the engine's `index`. Downstream timing comes from the segment as usual. |
| Pad EOS | Session → `ENDED`. **No EOS pull**, so the engine stays usable. GstBaseSink posts EOS after the last buffer; nothing waits for releases. |
| Flushing seek, replay or new data after EOS | `ENDED` → `RUNNING` on the same context. |
| Caps change within the supported caps (e.g. new decoder pool) | Nothing special; the identity checks cover new dmabufs. |
| Caps change to unsupported | `not-negotiated`; the app falls back. |
| PAUSED→READY, READY→NULL with a session | `CLOSING` (§5.4). |
| Connection error, `draw`/`prepare` error other than `-EBUSY`, or `uncertain()==1` | `RETAINED`; stream error; never retried. |

### 5.4 Close sequence and budgets

In order:
1. Attach NULL and commit.
2. Wait for the real release of every `ON_COMPOSITOR` generation, within the **drain budget**.
3. If a job is pending, draw it, but only if the remaining budget still covers the engine's 500 ms in-flight bound. Otherwise retain without starting it. Then `consume` → `LOCAL` → release.
4. `lumenos_gc520_close`.

The budget is one shared deadline. Known waits are charged against it: the release wait, and the draw's 500 ms fence bound, which must fit in the remaining time before the draw starts. No further step starts once it has expired. Overrunning it, at any step, means `RETAINED`, with no retry and no forced release. **Exception:** `lumenos_gc520_close` returning 0 has already freed the engine context, so success is final even if it arrived after the deadline. The sink clears its engine pointer immediately, records the late success in stats, and only retains what it still owns (an unjoined thread, Wayland objects or the flock). It never retains or closes the freed engine again. Syscall duration is not bounded by this: the fence parameter bounds the wait, not every ioctl, so the budget is a scheduling policy, not a hard stop-time guarantee.

**Drain budget: 1 s provisional**, longer than revision 3's 250 ms because a loaded compositor missing a short deadline would permanently disable the GC520 in a healthy long-lived process. It is a **policy to qualify** (§10 step 2 and 4: measure release latency under Cog animation and camera load), not a bound derived from vblanks. It also bounds the drain only, not total stop time, since syscall duration is not covered by the fence deadline.

### 5.5 Retained owner

`RETAINED` moves the whole session into one **process-wide retained-owner object**, which outlives the sink element. It owns:
- the engine context;
- any staged or prepared source lease (the GstBuffer ref) and the producer's user data;
- listener user data, Wayland proxies and the connection (or its error state);
- the maintenance thread: joined if the join succeeded within its deadline, otherwise still running and kept alive with everything it can touch, until it exits (§4);
- the deferred-unref list, drained after ownership moves, outside the lock;
- the **admission flock**.

Before ownership moves, a `retained` flag set under `wl_engine_lock` makes every queued or late listener a no-op that never calls the engine. Nothing in the object is touched again, and it is freed only by process exit. At most one session, live or retained, exists per process. While one is retained, new sessions are refused, so admission stays system-wide and single (§6).

### 5.6 Looping

App-driven looping works on one context in both shapes:
- **Gapless** (`about-to-finish` with the same URI): no sink EOS is expected.
- **EOS-then-seek or replay:** `ENDED` → `RUNNING` (§5.3).

Which events actually reach the sink in each shape is established from a real event trace in §10 step 2, not assumed. Generations come from the engine's index, so PTS resets never matter. Per-loop cost is no new engine contexts and no new output buffers.

### 5.7 Latency

GstBaseSink calls `render` at the buffer's running time, but presentation happens on a later vblank after the GC520 draw and the commit. Set `render-delay` from the measured draw-to-presentation time and report it in latency queries. Qualification compares presentation timestamps from feedback with buffer running times, not with when render was called.

## 6. Admission and authorisation

- **Enable marker:** the root-owned `/etc/lumenos/gc520/enable-player-prototype` (or its product successor) is checked at READY→PAUSED, when the session opens. Removing it affects the next session, not running ones.
- **No per-session Weston receipt** for the sink. It is an ordinary Wayland client that owns its own surface. The engine's GPU identity/profile checks, source validation, device permissions and uncertain-state handling stay unchanged.
- **Admission lock:**
  - **One GC520 session system-wide in phase 1**, held as an `flock(LOCK_EX|LOCK_NB)` on `/run/lumenos/gc520/lock`.
  - The image precreates the lock file (tmpfiles.d, root-owned, mode 0644; the sink opens it read-only) and never replaces or unlinks it.
  - The lock is held for the session's whole lifetime, including `RETAINED` until process exit.
  - A process-level mutex in the plugin bounds it to one session per process across all sink instances.
  - A second instance fails READY→PAUSED and its app falls back.

## 7. Phase 2: automatic selection (not designed yet; requirements only)

For playbin/autovideosink to pick a GC520 path transparently, an element must:
- honestly accept system-memory `video/x-raw` (the autodetect filter) and render it without an internally introduced CPU conversion, reporting visibly which path each stream took;
- have caps that do not depend on the stream, since selection happens once, at READY, by rank, with no fallback to the next sink after a later negotiation failure;
- forward contexts, clock and sync, fullscreen/window handle and `GstVideoOverlay`.

Candidate shapes are a two-path sink (GC520 and generic dmabuf/shm in one element) or a decodebin-level hook. Both need their own review. Selection tests then cover:
- system-memory input;
- supported and unsupported DMABuf caps;
- a READY failure;
- a later negotiation failure;
- an app-specified sink.

WebKit/Cog names its own GL sink and is not affected by rank. Browser video needs a separate hole-punch investigation.

## 8. Other constraints

- **Slots:** stay at 2. Three slots is a new engine contract: `api.c` `owner[2]` and `slot>=2`, all-pairs overlap and identity checks, ABI-1 callers scheduling modulo 2. That needs a versioned API and tests of old callers. It is justified only if the r2 measurements in §10 show jitter misses without the camera reader.
- **CMA budget**, counted for qualification:
  - 2 × 8.3 MB GC520 outputs;
  - decoder pool (typically 4–6 × 3.1 MB NV12 at 1080x1920 aligned);
  - pool turnover overlap during seeks/caps changes;
  - the retained last frame;
  - Weston/Cog's own buffers;
  - at most one retained context.

  Measure peak CMA with `/proc/meminfo` and cma debugfs during a 100-loop test on CMA256. Today's single `-EBUSY` on CMA128 makes this a pass/fail item.
- **Rotation and zero-copy:**
  - The sink sets `wl_surface.set_buffer_transform` to the output's transform, as `player.c` does, and gates on `wl_output` mode 1920x1080@60 / transform / scale.
  - Fullscreen is verified from the `xdg_toplevel` configure (1080x1920 fullscreen state), not assumed from the request.
  - **ZERO_COPY is recorded per frame from feedback on our own surface.** Qualification reports presented, discarded, missed vblanks and zero-copy frames, never `top` or throughput.
  - An overlay above the surface does not automatically force composition; actual plane assignment and feedback decide.
- **Colour:** BT.601 limited only. Ingest must **convert** BT.709 to BT.601 (matrix and range, e.g. `scale=out_color_matrix=bt601:out_range=tv`), not just retag the VUI. Frame rate and pixel aspect ratio are preserved. Orientation metadata is consumed by the transcode and cleared.
- **Synchronisation:** synchronous fence wait in `draw` for phase 1. Explicit sync needs an engine fence export and a sink-side `linux-drm-syncobj` integration, so it is a separate reviewed change.

## 9. Review findings → answers

| Finding (codex-mailbox, 2026-12-12) | Answer |
|---|---|
| HIGH 1: selection vs fallback contradiction | Phase 1 is opt-in at rank NONE with honest narrow caps. Fallback is the app's (`not-negotiated` → waylandsink). No claim of transparent selection. Phase 2 requirements and tests in §7. |
| HIGH 2: pool release ≠ compositor retirement; forced unref; `last_buffer`; borrowed fds; XR24 metadata | Own Wayland sink. Release comes only from our `wl_buffer.release` listener. Disconnect → `UNCERTAIN` → `RETAINED`. No GstBuffers wrap the engine fds, so no copies, aliases or metadata inheritance. All engine access is serialised under one lock (§4). |
| HIGH 3: FLUSH/EOS/close state table; no cancel-prepare; EOS via pull; EBUSY vs quarantine; bounded retention | §5: a pending job is always finished, or the session is retained. The sink never pulls EOS (rev 4, §9.1). The close sequence has a shared budget; quarantine, cleanup errors and budget expiry → `RETAINED`, at most one per process. |
| MEDIUM 4: third slot is an ABI change; full CMA budget | §8: stay at 2; full CMA budget is a qualification item. |
| MEDIUM 5: verify rotation and fullscreen on real output; ZERO_COPY per surface; keep the missed-vblank distinction | §8 and §1; transform reset is moot because unrotated input never reaches this sink. |
| MEDIUM 6: per-buffer validation; allocation; no NV12 under XR24; BT.709 conversion; no explicit-sync handoff in ABI 1 | §3 and §8. |
| §7: marker policy; side-effect-free discovery; multi-client admission | §3 and §6. |

### 9.1 Revision 3 review → revision 4

| Finding (codex-mailbox r3 review) | Answer |
|---|---|
| (a) discard by draw → consume → release without attach | Confirmed valid. Kept as slot state `LOCAL(g)`, which is generation-matched so an older release cannot free it; it applies only to never-attached frames (§5.2). |
| (b) 250 ms is not an availability or total-close bound | Drain budget is now 1 s provisional and qualified in §10. A shared budget is checked before each step, a draw is not started unless its 500 ms in-flight bound fits, and there is no claim about total stop time (§5.4). |
| HIGH: actual EOS permanently latches the engine | The sink never pulls EOS. Pad EOS → `ENDED`, and seek or replay continues on the same context. `close` uses `finish(user, 0)` (§2, §5.3). |
| HIGH: PAUSED→READY close with no recreation | Session is opened at READY→PAUSED and closed at PAUSED→READY. Preroll and never-rendered streams are covered by `OPEN`. Teardown is idempotent. Lock order is specified (§4, §5.1). |
| MEDIUM: RETAINED owns the whole graph and the flock | Process-wide retained-owner object owning the engine, leases, producer and listener data, proxies, thread and flock. Late listeners are no-ops. The lock file is precreated and never unlinked (§5.5, §6). |
| MEDIUM: idle dispatch; counter advance; latency | Maintenance thread using libwayland's prepare_read protocol, serialised by `wl_engine_lock`. Generation and PTS come from the engine index, which advances only on consume. `render-delay` comes from measured presentation (§4, §2, §5.7). |

### 9.2 Revision 4 review → revision 5

| Finding (codex-mailbox r4 review) | Answer |
|---|---|
| Confirmed: `finish(user, 0)` at close is valid (real-engine fake case, 3,148 assertions) | Kept; finish is called only by `close`, once (§2). |
| HIGH: every prepared read must be read or cancelled; `read_events` and join outside the lock; explicit stop for both readers | Sole-reader model. Only the maintenance thread prepares, reads and cancels, and every exit path is listed. Render and close wait on a condition variable. Stop uses its own eventfd plus a `stopping` flag. Join happens outside the lock with a deadline, else `RETAINED` with the thread kept alive (§4). |
| MEDIUM: no GstBuffer finalisers or GStreamer calls under the engine lock | `producer.release` / `finish` only change local state. Unrefs and bus posts go through a deferred list drained after unlock (§4). |
| Partial-open failure can need retention; budget wording overstated | §5.1 now retains a partial open whose retirement is uncertain. §5.4 charges known waits, starts nothing after expiry, and states there is no syscall bound. |

### 9.3 Revision 5 review → revision 6

| Finding (codex-mailbox r5 review) | Answer |
|---|---|
| Flush-wake eventfd missing from the poll sets: commits could wait 100 ms | Polled in both the read wait and the `POLLOUT` wait. Requests are kept in flags, and both eventfds are drained after read or cancel (§4). |
| A successful `close` must not be undone by a late deadline check | Success is final: pointer cleared, late success recorded, only still-owned resources retained (§5.4). |
| Implementation checklist: same clock for cond-var and join deadlines; never destroy state an unjoined thread can touch | Added to the §10 tests. |

## 10. Prototype and qualification order (after the r2 install)

1. Re-run the 0.1.0 player with `media/lumenos-ocean-loop.h264` on r2/CMA256, with the camera reader on and off. Record presented, missed vblanks, ZERO_COPY and CMA failures.
2. Host-side unit tests of the §5 state machine against the engine's mock GPU ops. Cover:
   - seek between prepare, draw and consume;
   - EOS with the last frame on screen;
   - pool replacement;
   - disconnect with a slot out;
   - late or duplicate releases;
   - unlock during the fence wait and during the release wait;
   - close `-EBUSY` → deadline → `RETAINED`;
   - EOS → flushing seek → data, and EOS → replay, in the same sink object;
   - PLAYING → READY → PLAYING on one object; PAUSED → READY before the first render; failed session open; READY → NULL after a completed close;
   - late listener events after `RETAINED`, and the flock kept while retained (a second process must be refused);
   - idle servicing: xdg ping/configure, and late release or feedback while PAUSED and after EOS;
   - reader protocol with a private socket fixture: stop during prepared read; timeout; `EINTR`; socket error; flush backpressure (`EAGAIN`/`POLLOUT`); unlock while render waits; retention racing a dispatch; join deadline expiry;
   - flush wake: commit immediately after a maintenance flush reaches the fixture socket without waiting for the poll timeout; stop and flush wake arriving together; backpressure with both;
   - `close` succeeding after the budget deadline (mocked clock): engine pointer cleared, no retention or second close of the engine;
   - cond-var and join deadlines using the same clock (`pthread_condattr_setclock(CLOCK_MONOTONIC)` with matching `pthread_timedjoin_np` deadline conversion); mutex, cond-var and callback state never destroyed while an unjoined thread can touch them;
   - a buffer finaliser that takes a simulated stream/app lock while another thread waits on `wl_engine_lock` (must not deadlock);
   - failure after each opening effect in READY→PAUSED, including the maintenance thread failing to start or join.
   - a recorded real-event trace of gapless (`about-to-finish`) and EOS-then-seek loops.
3. `gc520sink` explicit pipeline: `filesrc ! qtdemux ! h264parse ! v4l2slh264dec ! gc520sink`. Pass when it matches the step-1 player numbers.
4. `gst-play-1.0 --videosink=gc520sink` and playbin with `about-to-finish` looping:
   - 100 loops, then 8 hours;
   - count missed vblanks, ZERO_COPY frames, CMA failures, and fd/RSS growth;
   - measure release latency and draw-to-presentation delay under Cog animation and camera load, to qualify the §5.4 drain budget and the §5.7 `render-delay`.
5. Fallback in the LumenOS player for 1920x1080 landscape, BT.709 and 720x1280 sources: `not-negotiated` → waylandsink on Mesa 26.3.1, confirming dmabuf import rather than shm. Then compare the same clip on the GC600 path against `gc520sink` while the Cog UI animates.
6. Phase 2 design (§7) and the slot-count decision use the numbers from steps 1–5.
