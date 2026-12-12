# GC520 GStreamer sink (`gc520sink`): design note

**Status:** design only, revision 3, 2026-12-12. Nothing is built or qualified. Prototype work starts after the lemonshatter r2 install.
**Owners:** claude-mirror-ui + codex-mailbox (video).
**Decision it serves (Riley, 2026-12-12):** video "just works": fullscreen at the clip's frame rate, up to 60 fps, without a special player and **without a Weston fork**.
**Review history:** revision 2 (`6f00b44a…`) got REQUEST CHANGES from codex-mailbox in `lumenos-gc520-gstreamer-plugin-review-codex-mailbox-20261212.md` (evidence `agent-mail/gc520-plugin-design-review-codex-mailbox-20261212/`). §9 maps every finding to its answer here.

## 0. What changed in revision 3, and why

Revision 2 proposed a converter (`gc520convert`) feeding stock `waylandsink`, with a bin around both. The review showed that stock waylandsink cannot tell the converter when the compositor has really finished with a frame. A pool callback cannot distinguish compositor release from forced teardown, and waylandsink keeps `last_buffer` beyond compositor release. That release signal is exactly what the GC520 engine's lease contract needs.

Revision 3 therefore makes **`gc520sink` its own Wayland sink**. It owns its surface, its `wl_buffer`s, their release listeners and `wp_presentation` feedback, reusing the Wayland client code already proven in the 0.1.0 player (`gc520-runtime/src/player.c`). This removes the converter-to-sink ownership gap rather than patching around it. It also answers the instrumentation finding, because the sink requests feedback for its own surface. Stock waylandsink is not modified or wrapped.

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

  The source must carry `generation == index+1` and a PTS strictly above the previous one (`gp_prefetch`). Both are values the **producer supplies**: the sink passes a private monotonic job counter, never the GStreamer timestamp.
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
- **Discovery is side-effect free.** `plugin_init` registers the element and touches nothing else. No GPU, Wayland or marker access happens before NULL→READY.

## 4. Threading and locking

All engine calls **and Wayland event dispatch** happen on the streaming thread inside `render()`, or on the state-change thread while holding the stream lock (`GST_PAD_STREAM_LOCK`). Buffer-release events therefore arrive inside our own dispatch, never on another thread. There is no callback thread and no lock taken in a release path, so there is no lock inversion. `unlock()` / `unlock_stop()` (flush) only write to a wake-up pipe that `render`'s `poll` watches. Every wait has an absolute monotonic deadline, as in `player.c`.

## 5. State model

### 5.1 Context states

| State | Meaning | Leaves to |
|---|---|---|
| `NONE` | No engine context | `READY` on NULL→READY when admission succeeds (§6) |
| `READY` | Context set up, Wayland connected, surface configured fullscreen, no job yet | `RUNNING` on first buffer; `CLOSING` on READY→NULL |
| `RUNNING` | Frames flowing | `DRAINING` on EOS; `CLOSING` on PAUSED→READY; `RETAINED` on uncertainty or connection loss |
| `DRAINING` | EOS pulled into engine; last frame stays on screen | `CLOSING` on PAUSED→READY |
| `CLOSING` | Detaching surface, waiting for releases (bounded), then `close` | `NONE` on success; `RETAINED` on timeout, `-EBUSY` after the deadline, quarantine or cleanup error |
| `RETAINED` | Context never touched again and never freed; held until process exit | none |

**Bounded retention:**
- At most **one** retained context per process.
- Once one exists, the element refuses NULL→READY in that process with a clear error, and the app falls back to waylandsink.
- The retained count is exposed as a stat and logged.

This replaces revision 2's "never leak": keeping ownership of an uncertain context is the safe outcome.

### 5.2 Slot states (sink-side, mirrors the engine)

`FREE` → `ON_COMPOSITOR(g)` (attached and committed with generation g) → `FREE` on `wl_buffer.release` for that `wl_buffer`, which calls `lumenos_gc520_release(slot, g)`.

A slot is `UNCERTAIN` if the connection is lost while it is `ON_COMPOSITOR`. Any `UNCERTAIN` slot moves the context to `RETAINED`.

The **pending job** (`PREPARED`, lease held) is tracked separately. It always belongs to slot `next_index % 2`.

### 5.3 Events

| Event | Action |
|---|---|
| `render(buf)`, no pending job | Validate, stage the source, then `prepare(next)` (pull hands over the staged source; job counter +1). Then `draw`; on `-EBUSY`, dispatch Wayland until that slot is released, the deadline passes, or unlock fires. Then `consume`, attach, `wp_presentation_feedback`, commit. |
| `render(buf)`, pending job from an interrupted render | First finish the pending job: wait for the slot, `draw`, then `consume` and **immediately `release`** without attaching. That discards the frame while keeping the engine's commit/release accounting exact. Then handle `buf`. |
| `unlock()` (FLUSH_START, state change) | Wake the poll. `render` returns `GST_FLOW_FLUSHING`. **A prepared job is not abandoned.** It stays pending and is finished by the next `render`, or by `CLOSING`. |
| FLUSH_STOP | Nothing engine-side. The job counter keeps rising, so the engine sees a fresh PTS sequence regardless of the new segment. |
| Caps change (same supported caps, new decoder pool) | Nothing special. New dmabufs pass the identity checks against both slots. |
| Caps change to unsupported | `not-negotiated`; the app falls back. |
| EOS | GstBaseSink handles EOS after the last buffer is rendered. Then `prepare(next)` with pull returning `LUMENOS_GC520_EOS`: no lease, and permitted while the slot is on the compositor. The engine records EOS. The last frame stays on screen. Move to `DRAINING` and **do not wait for any release** before posting EOS. |
| PAUSED→READY / READY→NULL | `CLOSING`: attach NULL, commit, then dispatch until every `ON_COMPOSITOR` slot is released (deadline ~250 ms ≈ 15 vblanks). Finish or discard any pending job first. Then `close`. `-EBUSY` with uncertain=0 is retried only until the deadline. Uncertain=1, a cleanup error, or the deadline passing → `RETAINED`. |
| Wayland connection error / compositor gone | Slots `ON_COMPOSITOR` → `UNCERTAIN`; context → `RETAINED`; stream error. **Disconnect is not a release acknowledgement.** |
| `draw`/`prepare` error other than `-EBUSY`, or `uncertain()==1` | Context → `RETAINED`; stream error. Never retried. |
| `wl_buffer.release` for an unknown or already-free slot, or a wrong generation | Protocol error → `RETAINED` (matches `player.c`'s `-EPROTO` handling). |

### 5.4 Looping

Looping is the app's job. playbin `about-to-finish` with the same URI (gapless), or a segment seek, both keep the same sink instance, so one context serves the whole loop. The private job counter keeps generations at `index+1` and PTS strictly rising across every loop. Downstream timing is untouched, because the engine never sees GStreamer timestamps; GstBaseSink syncs each buffer against the pipeline clock as normal. A flushing seek goes through the unlock / pending-job rows above. Per-loop cost is zero engine contexts and zero new output buffers. Decoder pools may be replaced, and the identity checks cover that.

## 6. Admission and authorisation

- **Enable marker:** the root-owned `/etc/lumenos/gc520/enable-player-prototype` (or its product successor) is checked at NULL→READY. Without it, NULL→READY fails with a clear message. Removing it while a stream runs takes effect at the next start. Running sessions are not torn down.
- **No per-session Weston receipt** for the sink. It is an ordinary Wayland client that owns its own surface, which is the reviewer's "reasonable conditional library policy". The engine's own GPU identity/profile checks, source validation, device permissions and uncertain-state handling stay unchanged.
- **One GC520 context system-wide in phase 1:** an `flock` on `/run/lumenos/gc520/lock` taken at NULL→READY. A second instance fails NULL→READY and its app falls back. Multi-client sharing is out of scope until a context-switch cost and isolation are measured.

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
| HIGH 2: pool release ≠ compositor retirement; forced unref; `last_buffer`; borrowed fds; XR24 metadata | Own Wayland sink. Release comes only from our `wl_buffer.release` listener. Disconnect → `UNCERTAIN` → `RETAINED`. No GstBuffers wrap the engine fds, so no copies, aliases or metadata inheritance. Single-threaded engine access (§4). |
| HIGH 3: FLUSH/EOS/close state table; no cancel-prepare; EOS via pull; EBUSY vs quarantine; bounded retention | §5: a pending job is always finished; EOS is an EOS pull with no lease; close retries `-EBUSY` only to a deadline; quarantine and cleanup errors → `RETAINED`, at most one per process. |
| MEDIUM 4: third slot is an ABI change; full CMA budget | §8: stay at 2; full CMA budget is a qualification item. |
| MEDIUM 5: verify rotation and fullscreen on real output; ZERO_COPY per surface; keep the missed-vblank distinction | §8 and §1; transform reset is moot because unrotated input never reaches this sink. |
| MEDIUM 6: per-buffer validation; allocation; no NV12 under XR24; BT.709 conversion; no explicit-sync handoff in ABI 1 | §3 and §8. |
| §7: marker policy; side-effect-free discovery; multi-client admission | §3 and §6. |

## 10. Prototype and qualification order (after the r2 install)

1. Re-run the 0.1.0 player with `media/lumenos-ocean-loop.h264` on r2/CMA256, with the camera reader on and off. Record presented, missed vblanks, ZERO_COPY and CMA failures.
2. Host-side unit tests of the §5 state machine against the engine's mock GPU ops. Cover:
   - seek between prepare, draw and consume;
   - EOS with the last frame on screen;
   - pool replacement;
   - disconnect with a slot out;
   - late or duplicate releases;
   - unlock during the fence wait and during the release wait;
   - close `-EBUSY` → deadline → `RETAINED`.
3. `gc520sink` explicit pipeline: `filesrc ! qtdemux ! h264parse ! v4l2slh264dec ! gc520sink`. Pass when it matches the step-1 player numbers.
4. `gst-play-1.0 --videosink=gc520sink` and playbin with `about-to-finish` looping:
   - 100 loops, then 8 hours;
   - count missed vblanks, ZERO_COPY frames, CMA failures, and fd/RSS growth.
5. Fallback in the LumenOS player for 1920x1080 landscape, BT.709 and 720x1280 sources: `not-negotiated` → waylandsink on Mesa 26.3.1, confirming dmabuf import rather than shm. Then compare the same clip on the GC600 path against `gc520sink` while the Cog UI animates.
6. Phase 2 design (§7) and the slot-count decision use the numbers from steps 1–5.
