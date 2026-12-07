# Client receive timeline (r2 follow-up)

Adds diagnostic CLOCK_MONOTONIC timestamps only; the render executor, packet,
identity/oracle, resource-retirement predicate,8s payload, fences and watchdogs
are unchanged from r2. No additional GPU submit, visible surface, parent hook,
KMS request or device tracing is introduced. Exact r2 bytes remain frozen.

`client_receive_timing` contains:

- `presented_event_ns`: local receipt of our frame's presentation feedback.
- `detach_request_ns`: before queuing the NULL attach/commit.
- `detach_ack_ns`: receipt of that protocol sync acknowledgement.
- `role_request_begin_ns` / `role_request_end_ns`: local interval during which
  own xdg-role and wl_surface destroy requests were queued.
- `role_ack_ns`: receipt of the following protocol sync acknowledgement.
- `release_event_ns`: local receipt of the actual wl_buffer.release event.
- `final_sync_ack_ns`: receipt of final sync after wl_buffer destruction.
- `clock_id=1`, `event_clock_error=0` required for a software pass.

The actual server-provided presentation timestamp remains separately named
`presentation_timestamp_ns`; the two domains are CLOCK_MONOTONIC, but a local
receipt time is later than server generation and includes dispatch latency.
Role-request timestamps are QUEUING times, not a claim about the instant a
server-side object/ref was destroyed. Sync acknowledgements bound processing,
not display flip completion. Release may legitimately arrive before detach or
role removal on a copied/composited path. The checker accepts this ordering.

Saved analysis labels release receipt before-role-requests, during-role-processing,
or after-role-ack, and emits signed release-minus-role-request-end nanoseconds.
It always reports last_server_busy_ref_identified=false: timestamps alone do
not identify which GL/plane reference was the last holder. In particular,
callback receipt latency must not be presented as a pure page-flip duration.

`replacement_presentation_observed=false` is explicit. A client has no request
for another client's (Cog's) wp_presentation feedback. Requesting feedback for
our NULL/unmapped surface would not establish Cog's replacing frame. No extra
replacement buffer or parent/server instrumentation is added to manufacture an
answer. Own original frame feedback, actual release, final sync, external parent
health and a PRESENT observer are the available signals for this reviewed scope.

Any timestamp failure makes the operation fail; release itself is never invented
or suppressed. A genuine release still records its lifetime fact even if its
clock read fails. The backing lease is governed by actual release and both real
acknowledgements, unchanged from r2. No clock failure permits retry/reset/reuse.
The CPU-only adapter regression uses deterministic fake clocks and injects a
failure at every successful-path clock-read ordinal, with no real IPC/device.

This is an offline proposal requiring review plus a fresh visible authorization
with the user actually watching. It is still one frame, not panel60.
