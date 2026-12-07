# Source trace and limits

All references are to pinned Debian Weston14.0.2-1 and Wayland1.23.1-3 source
in source-identities.json, verified from the SDK provenance. XML copyrights and
permissive notices are retained verbatim. These are source observations, not
claims about an unobserved live import or plane assignment.

* compositor.c9576 advertises wl_compositor5; bind4 for damage_buffer. No v6
  preferred-buffer-transform event is assumed. presentation-time is v1.
* linux-dmabuf.c1100 advertises3/5. Binding3 uses modifier events. Require exact
  XR24+LINEAR0, not implicit MOD_INVALID. fb.c375 rejects INVALID scanout imports;
  actual format/modifier/import/plane acceptance still has runtime gates.
* compositor.c4596/4821 and1256 combine inverse buffer transform with output
  transform. Exact upstream shared/matrix.c was compiled as a DEVICE-FREE CPU
  helper:6673 assertions show matching transforms cancel in all8 cases, and
  the source-to-physical map matches the proven GC520 CCW pixel-center map.
  Buffer transform90 on a1920x1080 buffer yields logical1080x1920 surface size.
* kms.c336 /state-helpers.c217 require resolved NORMAL without a plane rotation
  property. Pre-rotation can meet that condition; it does not promise scanout.
* state-propose.c1084 tags ZERO_COPY only for assignment to a non-cursor plane.
  compositor.c804 forwards presentation timestamp/sequence/kind. The adapter
  records kind8 separately: its absence is composited-copy evidence, not failure
  of the one-frame visible milestone and not permission to take DRM master.
* Wayland buffer.release means the consumer finished with the buffer. A GPU
  fence or presentation callback is insufficient. Detach sync plus release are
  both required here before exporter/producer retirement.
* kiosk-shell.c1040-1062 maps a new root tree;526-554 activates and records
  focused_surface without pointer/touch events.913-970 chooses/reactivates a
  same-output successor on role removal. Keyboard-only seat is sufficient for
  this path. Actual responsive Cog restoration remains an external observer gate.
* wl_display_connect_to_fd owns/closes its fd even on failure (client.c1205 in
  Wayland). The adapter must not close that fd again after calling it.

No live client/device execution happened in this handoff. The parent may decline
import, fullscreen, transform, timing flags or zero-copy assignment. Missing seat,
changed owner PID, output/profile/format changes and failed presentation all STOP.
No arbitrary substitute format, software converter or compositor swap is tried.
No generic blend/scale/tiling/other rotation operation or continuous composition
backend is introduced. Future live-frame rings must separately track every
producer/exporter/consumer lease across release and scanout retirement.
