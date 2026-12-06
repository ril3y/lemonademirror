# Mirror desktop, overlays and PiP — design sketch

Status: **offline design only**, 2026-12-06 (request received2026-12-05). No shell/renderer/player/UI code,
service, device or display session is changed by this document. No hardware or
performance qualification is implied. Held lemonshatter restore/lib/sdp/main
files remain outside scope.

The first implementation should reuse the current GC600 GL renderer, managed
Weston process, seat/VT lifecycle, pinned graphics selector and client launchers.
GC520 acceleration is an optional backend milestone, never a prerequisite for
the mirror desktop. Layout policy and renderer acceleration are separate seams.

## Current architecture and the missing piece

Today `mirror-compositor` explicitly launches Weston14 with kiosk-shell. The new
application baseline is `ui/lumenos-ui/`, a web UI with the registry/component
contract in [the app-platform design](lumenos-ui-apps.md); the older Qt scaffold
is not assumed to be the final host. `lumenos-media-play` is a gated standalone
file test with a fullscreen sink. Those are useful test paths, **not an existing
overlay/PiP desktop**. Kiosk-shell deliberately makes top-level windows fullscreen;
see [upstream kiosk-shell](https://wayland.pages.freedesktop.org/weston/toc/kiosk-shell.html).
Setting an app-id or removing one fullscreen property does not implement layout,
z-order, gesture focus or video embedding.

Propose a small **mirror shell policy module** for the existing Weston14 process,
compiled against the exact image's libweston/libweston-desktop ABI. It owns
managed surface roles, placement, clipping and focus, leaving DRM/KMS, the GL
renderer and input/seat infrastructure with Weston. A mirror-desktop controller
in the UI process supplies bounded scene/layout intent through a narrow private
protocol. The current kiosk profile remains the default and recovery baseline.
Do not assume an unimplemented wlr-layer-shell extension exists in stock Weston.

One existing PAM/logind seat0/tty2 session and one `wayland-lumenos` socket remain.
The UI/controller/media processes run as the same unprivileged mirror user,
without new VT/PAM sessions. No compositor dependency is added before NM, SSH or
critical firstboot. No nested compositor, Xwayland or software-renderer fallback
is needed for this design.

The target is a kiosk **Wayland web runtime** hosting the new app platform, with
an explicit native scene/media bridge. No production browser/WebKit runtime or
matching artifact is selected/qualified by this sketch; the image's existing Qt
packages and native-ELF UI release plumbing do not supply one automatically.
App APIs remain independent of that host choice. DOM `home-glance`/`full`/`pip`
containers in a preview are logical surfaces, not separate Wayland buffers or
proof of native PiP acceleration. A host adapter must expose supported native
roles and report unavailable capabilities honestly until implemented.

## Surface tree and responsibilities

All rectangles below use logical portrait coordinates,1080x1920 at scale1.
Bottom-to-top order is explicit and independent of client creation order:

| Layer | Surfaces and behavior | Opacity / input |
|---|---|---|
| Base | A compositor-owned solid black view; optional static ambient art below content | Opaque, no input region |
| Ambient media | Optional future background video; disabled in the initial PiP baseline | Opaque where it draws; never requires blur |
| Content | Ordered PiP video views, each with independent crop/destination and aspect policy | Opaque rectangular video by default |
| Widgets | A few grouped web-host widget surfaces: clock, weather, information, controls | Premultiplied alpha only where needed; precise input regions |
| Interaction | Focus outline, gesture affordance, bounded popup/resize handles | Small transient damage, never a full-screen effect |
| Session diagnostics | A bounded status/recovery view owned by shell policy | Explicit priority; not a camera-frame/debug-image surface |

Physical reflection comes from the mirror glass. Black output minimizes emitted
light; a transparent Wayland window does not itself produce a reflection. Keep
one opaque black base rather than interpreting every empty region as an effect
that needs rendering. Current SDR/XRGB output is the initial target.

Use a few grouped widget surfaces initially, not one surface per glyph. An
always-fullscreen transparent web-host window is a compatibility option, not the
preferred sparse layout: it can create unnecessary blending/damage over video.
The UI host release needs a real multiwindow/widget mode and per-process renderer /
first-frame evidence; an installed artifact alone does not prove those features.
Do not require a new buffer for an unchanged clock or information widget.

```mermaid
flowchart LR
    Q[Web UI host and sparse widget surfaces] --> S[Mirror shell policy in existing Weston]
    V[Gated Hantro player: NV12 DMABuf surface] --> S
    G[Future gesture events and latest state] --> Q
    S --> R[Existing GC600 GL renderer]
    S -. complete supported frame only .-> D[Optional qualified GC520 backend]
    R --> K[Existing LCDIF KMS output]
    D -. same output contract .-> K
```

The controller assigns stable logical roles such as `clock`, `info.main` and
`video.pip.1`; the shell associates them with launched client/surface generations.
App-id strings are useful routing metadata, not authentication. Limit the private
layout-control channel to the managed controller and its child capabilities;
validate peer identity, object ownership, counts and geometry. This is a
single-user appliance session, not an isolation claim between mutually hostile
applications running as the same UID. No interface grants root/device-write
privileges or arbitrary command execution.

Normal media windows use xdg-shell roles; shell policy places them in content
views and clips them to the assigned destination. UI widgets can remain in their
own process/Wayland connection. Do not try to parent unrelated clients' raw
wl_surface handles as though they were interchangeable: true subsurface embedding
requires an explicit shared-client/display integration. Wayland defines surface
roles, subsurface ordering and buffer lifecycle; see the [protocol specification](https://wayland.freedesktop.org/docs/html/apa.html).

## Rotation and frame geometry

Keep the distinction exact: the physical LVDS mode is **1920x1080@60Hz**, while
the shell exposes a logical **1080x1920** portrait desktop. Weston owns the
single `rotate-90` output transform. Client widgets and PiP destinations use
logical coordinates without another global transpose. Console `fbcon=rotate:3`
is a separate console path, not graphics rotation configuration.

The renderer applies the output mapping once. A GL draw can combine that mapping
with composition; an additional full-frame rotation pass is not inherently
required. Actual driver resolve/pass counts must still be measured. A future2D
backend must likewise prove its combined conversion/rotation path rather than
inserting a pre-rotation RGB image by default. Output properties and repaint
responsibilities belong to Weston; the [upstream output model](https://wayland.pages.freedesktop.org/weston/toc/libweston/output.html)
is conceptual guidance, not permission to use a newer API with our pinned14ABI.

Each PiP has separate source crop and logical destination. Default to preserving
aspect ratio with an explicit background, not silently stretching or cropping.
For example a640x360 destination is appropriate for a16:9 stream. A full-panel
portrait mode is an explicit layout operation, not the default behavior of every
new video window. Moving a window does not rotate its decoder buffer on the CPU.
NV12 crops must respect chroma alignment and buffer bounds; clip after the
specified source-to-destination mapping, rounding damage outward conservatively.

## PiP media path

Start from the existing H.264/MP4 test path:

```
file FD -> qtdemux -> h264parse -> v4l2slh264dec
  -> LINEAR NV12 DMA_DRM / DMABuf -> bounded presentation queue
  -> Wayland video surface -> existing GC600 GL composition -> LCDIF
```

A future managed-player adapter should create a non-fullscreen managed window,
receive its role/size from shell policy and acknowledge configuration before
presenting correctly sized content. GStreamer's [waylandsink](https://gstreamer.freedesktop.org/documentation/waylandsink/index.html)
supports its own window, a fullscreen setting and an overlay interface, but the
installed plugin/version and actual negotiated path must be qualified. Removing
`fullscreen=true` from today's CLI is not the whole implementation.

Use a small native media controller or evolve the existing file-player helper;
keep the fixed decoder/import requirements and source-by-FD discipline. Do not
interpolate file names into pipeline grammar, let gesture events supply shell
commands, or silently choose decodebin/converter fallbacks. A content ID must
resolve through an approved local media catalog to a retained regular-file FD.
This sketch does not introduce network-media policy.

Browser HTML video is not automatically this Hantro/GStreamer path. Keep video
in a separate managed surface first, reached through the native media bridge;
do not silently replace it with a browser software decoder/texture upload. A
shared-display GstVideoOverlay or texture adapter is a later qualified host
integration. Similarly, the older Qt Multimedia/QML route uses an inspected
FFmpeg backend and is not proof of the qualified GStreamer path. Do not lose the
known DMABuf contract merely to simplify embedding in either toolkit.

The scene model allows several PiP slots, but begin qualification with one
stream. Multiple streams need measured decoder scheduling, buffer/DPB memory,
GPU/DDR headroom and presentation deadlines before increasing the allowed count.
Smaller on-screen PiP reduces destination work; it does not shrink a1080p source
decode/tiler allocation. Prefer appropriately authored smaller media for PiP when
its quality and actual decoder constraints have been tested.

## Damage, pacing and resource ownership

- Surface commits carry buffer/region changes; a static widget reuses its buffer.
  Do not repaint on every unchanged gesture-health or presence heartbeat.
- Moving, resizing or removing a view damages BOTH its previous and new bounds.
  Composite all visible layers intersecting that region in z-order, clearing the
  exposed base first. Track backbuffer age/accumulated damage; a reused buffer
  cannot assume the immediately previous frontbuffer's contents.
- Opaque regions are truthful optimization hints. Do not mark translucent widget
  pixels opaque to force a faster path. Bound alpha overlap, popup size and
  widget count; no live full-screen blur/glass, full-screen ShaderEffectSource,
  HDR or extra16F composition target in the initial profile.
- The reported blur workload near12fps is a warning for that workload, not a
  universal simple-alpha limit. Flat fills, cached glyphs/icons and small alpha
  affordances are the baseline; qualify gradients/rounded edges individually.
- A30fps PiP may update at30 while the display scans at60 and an unchanged clock
  updates at1Hz or less. Do not duplicate source frames just to report60fps.
  Sparse repaint reduces rendering work, not the fixed full-panel scanout reads.
- Bound ready-to-present queues (initially no larger than today's3-buffer
  presentation queue per player, subject to measured budget). Drop superseded
  presentation frames instead of growing latency; never release a codec's DPB
  references prematurely or CPU-map/copy pixels to repair an import failure.
- Acquire synchronization and buffer leases survive until GPU use AND relevant
  KMS scanout retirement complete. Importing a buffer is not a release event.
  Follow actual negotiated implicit/explicit synchronization; do not assume
  every Wayland client supports a particular explicit-sync protocol.

For scene/layout changes, stage a generation of placement/z-order metadata and
apply it at one compositor repaint boundary. Buffer commits from independent
clients are still asynchronous. Retain old valid content while awaiting new
configured buffers, with a bounded timeout/degraded state; do not claim atomic
cross-client pixel updates or block the whole desktop on a missing widget.

## Acceleration interface: policy above, implementation below

This is a **proposed internal contract**, not an existing public Weston API or
an implemented GC520 driver. Keep a small adapter at the renderer boundary;
layout/controller code must not issue etnaviv command packets or choose pipe
indices. The UI host still rasterizes its own widgets through its qualified path even
if2D later composites their buffers.

| Operation | Inputs / result |
|---|---|
| `probe` | Actual GPU model/revision/driver and importer identity -> versioned capability set |
| `validate_frame` | Complete ordered frame plan + target layout -> supported plan or explicit decline, before submission |
| `prepare_frame` | Import/retain buffers and acquire sync, allocate/reuse a bounded output target; failure submits no output work |
| `compose` | Accepted plan -> output lease, completion synchronization, backend identity and operation summary |
| `retire` | GPU/KMS completion -> release imported/output leases and advance damage history |

A versioned frame plan needs:

- Frame ID, scene generation, clock domain/deadline, logical/native sizes,
  output transform and conservative native damage rectangles.
- Per surface: immutable buffer generation, actual DRM format/modifier, plane
  FDs/offsets/strides and bounds, source crop, destination/clip, z-order,
  opacity, premultiplied/opaque semantics and explicit color matrix/range.
- Target: an allocator-owned scanout-compatible layout, initially LINEAR
  XRGB8888 at native1920x1080, pitch/bounds and acquire/reuse conditions.
- Ownership of every imported FD/reference and completion fence. NV12's two
  planes may share one underlying FD; never infer FD count from plane count.
  If crossing a process boundary, transport FDs explicitly; JSON FD numbers are
  not portable handles. Do not log frame contents.

GL uses existing Weston import/composition mechanisms. Initially choose either
that complete-frame path or a proven2D complete-frame path. Do not mix two
renderers writing the same target without an explicit proven ordering/lifetime
contract. GC520 may accept a frame only if ALL visible buffers, blending,
format/modifier/color conversions, clips and transforms are supported. UI buffers
may be tiled or carry auxiliary layout information that a2D importer cannot use;
do not force LINEAR_PE/TS feature overrides to make a capability check pass.

Unsupported work declines before submission and uses GL with a recorded reason.
After a submission failure, preserve outstanding leases/fences, present only a
known valid frame and mark2D degraded; do not reuse a partially written target
or spin in a retry loop. Recover via a bounded state transition, not unbounded
GPU waits on the Wayland dispatch thread. Changes to backend/profile readiness
must be truthful: a2D renderer needs its own actual-device/pipe/import/fence
evidence, not a fabricated GC600 GL readiness log.

GC520 work is coordinated with codex's [enablement design](lumenos-gc520-enablement.md):
the initial component is a userspace `liblumenos-etna2d` encoder plus correctness
harness, not a missing kernel enable switch. Start with sequential source-over
operations: the older multi-source feature bit is clear in the reviewed hwdb
entry, and model/revision names or newer feature words do not establish batch
support. Capability descriptors must include supported operations per source
and any proven source-count limit, not assume one multi-source instruction can
draw the whole scene. Its M1 PiP preprocessor remains a separately labeled
experiment; this desktop baseline does not depend on it. M2 final composition is
the optional renderer integration described here. Reconcile actual tested
import/fence/operation semantics before implementing that adapter.
Current facts are also in [GC520 exposure](lumenos-gc520-followup.md)
and the [GPU optimization assessment](lumenos-gpu-optimization.md). Both cores
share the aggregate etnaviv DRM device; no hard-coded second render node or
component index is part of this interface. PXP is not an available alternative.

## Gesture routing and presence seam

Reuse the existing gesture design's endpoints: discrete events on
`/run/lumenos/gesture.sock`, latest level state on `/run/lumenos/gesture.json`.
Choose one compatible transport: baseline proposal is Unix **SOCK_STREAM** with
bounded newline JSON records. A native bridge subscribes to the producer and
delivers typed events to the web UI's `ctx.gesture` hook through the chosen host
bridge; browser JavaScript cannot open an AF_UNIX socket directly. A preview can
use explicit fixtures, not pretend it has a native sensor connection. If a local
HTTP/SSE bridge is used, bind it to the intended local session/origin, bound its
queues and reject stale/replayed actions; do not expose a control endpoint on
the LAN by default.

The gesture draft currently mixes seqpacket/datagram with Qt QLocalSocket, which
is a stream API; its native Qt adapter, if retained, can use the same stream
framing ([Qt local sockets](https://doc.qt.io/qt-6.8/qlocalsocket.html)). A message
socket needs a separate native adapter and cannot be substituted transparently.
No extra bus or generic virtual keyboard/mouse is required.

Extend the drafted event fields with boot ID and producer-instance ID; deduplicate
by that pair plus seq, validate finite confidence/coordinates, clock/freshness,
bounded record size and vocabulary. On reconnect, use latest state for presence /
engagement but do not replay stale swipe edges. Bound server/client queues and
report sequence gaps; a socket alone does not guarantee lossless input across
disconnects. Peer credentials/file permissions restrict the intended producer
and consumers; a scene controller fans out accepted semantic intents.

Initial intents are `next_scene`, `previous_scene`, `engage`, `disengage`,
`focus_next` and activation of an allowed focused control. Extend move/resize/PiP
selection only after calibration and accidental-trigger tests. Camera coordinates
are not desktop coordinates: record the camera/mirror-to-logical mapping, and
define left/right in user-visible terms independently of the output90degree
transform. Reject uncalibrated pointer/dwell coordinates rather than clicking
arbitrary content. Physical pointer/keyboard hit testing remains normal shell
policy over explicit widget/video-control input regions.

Only the active managed mirror session consumes control gestures. When tty1 or
another session is active, do not inject keys into a console. Gesture failure
disables gesture control without stopping video, widgets, SSH or networking.
camhub remains the sole raw-camera producer; CV and frame acquisition remain a
separate lane, with no new exposure/format changes here.

Presence is a separate level/liveness contract for dim: retain epoch last-motion
at `/run/lumenos/presence` plus monotonic freshness at
`/run/lumenos/presence-health`, refreshed even while still. The future gesture
producer replaces the provisional standalone feeder when qualified, with one
writer and no overlapping sensor owner. Missing/stale health remains FULL
brightness; this design does not reinterpret a missing CV event as absence.

MediaPipe in a development browser is an explicitly selected gesture-source
adapter, not permission to open the Mirror's raw camera or load CDN scripts /
models. The production hook consumes a camhub-compatible qualified producer;
absent local assets/native bridge is an unavailable capability. Preference
changes, observed sensor state and applied device configuration are separate
states: the UI must not claim it enabled a hardware feature merely because it
saved a setting in a preview.

## Failure and recovery behavior

The kiosk/default path stays available while desktop code is unqualified. A
desktop prototype start failure uses the existing bounded compositor failure /
tty1 restoration, not an automatic stream of alternate compositor launches.
Controller/gesture loss disables new intents; it does not stop NM or SSH. A
disconnected widget/player is removed and its damaged area restored to the base;
release its buffers only after outstanding uses complete. EOS ends or dismisses
that PiP according to explicit scene policy, without autoplay/restart loops.
Allocation/fence/backend failures preserve a known valid frame or enter a
reported degraded state; they do not justify CPU-copy or speculative driver
fallback. Keep scalar health/backend/scene identities, not captured camera frames.

## Rollout and validation plan

1. **Design/host fixtures:** reconcile shell/gesture/acceleration contracts;
   test geometry, clipping, hit regions, damage unions, stale events, resource
   retirement and unsupported-backend decisions without a display.
2. **GL desktop prototype:** compile the shell policy against pinned Weston14
   and publish a matching web-runtime/UI/native-bridge feature artifact. Add an explicit default-absent
   desktop prototype marker and image checks that reject it in generic output;
   do not remove current media/dim gates or promote the stock graphics profile.
   Use the existing compositor lifecycle/health and a versioned shell identity.
3. **One PiP + sparse widgets:** only after final-image ABI/dependency and
   relocated Mesa gates, run a separately approved, user-watched/tone-first
   session. Verify z-order, alpha, native edges, aspect ratio, one output
   rotation, both client renderers, negotiated DMABufs and console rollback.
4. **Load/gesture qualification:** measure actual presentation intervals/late
   frames, CPU, DMABuf/CMA retention, clocks/thermal and DDR traffic. Compare
   static widgets, moving/overlapping widgets, PiP sizes and independently
   qualified source counts. Correlate live buffer provenance; sink fps is not
   physical flip rate. Qualify gesture freshness/reconnect/false-trigger behavior
   separately; do not import CV estimates as measured production performance.
5. **Optional GC520 backend:** require the driver lane's real format/modifier,
   CSC/rotate/blend, import/fence and output-retirement proofs first. Compare the
   SAME full scene against GL for passes/traffic, latency, power and correctness.
   Capability decline/fault and restoration to GL are acceptance cases, not
   reasons to silently enable experimental features.

The current legacy/CMA128 kernel remains the measurement baseline; a source-built
CMA256 candidate is a separate hardware decision. No porch, clock or memory-map
patch is part of the desktop design. No autoplay, new root privilege path,
GUI device-write command, backend promotion or production readiness is claimed.
