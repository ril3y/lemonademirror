# r1 failure and r2 teardown ordering

r1 was NOT a pass. Saved evidence: case589825/state9/error-110/cleanup-110,
renderstate6 with exact11412992B and known fence, one kind15 presentation,
hold8s complete, NULL detach sync acknowledged, zero buffer releases, no final
sync or explicit resource cleanup. The user was not watching. This establishes
in-band zero-copy non-cursor-plane presentation in pinned Weston, not observed
on-glass content, Cog restoration, consumer retirement or panel60. Post-exit
Weston-owned GBM scanout is not observation of the Cog UI. No repeat authorized.

## Source lifetime trace (pinned Weston14.0.2)

1. compositor.c2978-3021: weston_buffer_reference maintains busy_count;
   wl_buffer.release is emitted only when the last MAY_BE_ACCESSED ref drops.
   Removing one surface reference does not discard other renderer/backend refs.
2. state-propose.c158-162 takes a plane-state buffer reference for scanout.
   kms.c670 keeps the previous output state as state_last during asynchronous
   commit. drm.c316 frees that state at replacement flip completion;
   state-helpers.c104-108 then unrefs the framebuffer and buffer/release refs.
   Client protocol sync does not mean a replacement flip completed.
3. compositor.c342 invokes renderer->attach on a buffer-dirty paint node.
   gl-renderer.c3554-3603 takes its own surface-state busy ref, including the
   direct-placeholder branch. Thus kindZERO_COPY does not imply that no GL
   surface-state buffer ref exists. A zero-copy node may still have an unused
   renderer reference; this is reference tracking, not proof of GPU rendering.
4. NULL attach in compositor.c3270-3285 unmaps the view, destroys its paint nodes
   (2622-2672) and drops the core surface buffer ref. It does NOT destroy the GL
   surface state. gl-renderer.c3766-3795 drops that state's busy ref on the
   surface-destroy signal (listener installed at3828-3834). Without another
   attach to replace the renderer ref, it can remain until surface destruction.
5. desktop/xdg-shell.c742-747 forwards an unmapping commit but kiosk-shell.c993
   returns when width0. The kiosk successor selection is instead in
   desktop_surface_removed913-970, reached through desktop xdg role destruction
   (desktop/xdg-shell.c877-881 and1567-1577; desktop/surface.c146-170).

The r1 client waited for release before sending any xdg/surface destruction.
That creates a source-level circular prerequisite for its renderer reference,
and delays the shell action that can reactivate/repaint Cog. The capture cannot
identify each live refcount, so it does not distinguish a remaining GL ref from
an unreplaced plane ref. Both lifetimes demand that surface/role removal happen
before waiting for all consumer refs. Increasing a timeout would not fix this.

## Narrow r2 change

Unchanged visible payload and render pipeline; no register, identity, source,
expected-byte, submit, fence, import or allocator change. No timeout relaxation.

1. Detach NULL+commit and acknowledge protocol sync, as before.
2. Destroy only the client's xdg_toplevel, xdg_surface and wl_surface. Keep the
   wl_buffer PROXY alive, and keep ALL GPU/import/export/owner/producer refs.
3. Acknowledge a distinct role/surface-removal sync. This confirms requests were
   processed, not that the replacement scanout completed or Cog was seen.
4. Wait for actual wl_buffer.release on the STILL-LIVE proxy. Permit an earlier
   genuine release too (composited-copy consumer may release before detach).
5. Destroy that wl_buffer proxy only after release; final server sync; only
   then allow qualified renderer/owner/producer cleanup. Require both detach
   and role-removal acknowledgements plus real release in the lease predicate.

New reported fields: roles_destroyed, role_removed_acknowledged. An uncertain
wait or lost connection still retains backing resources, returns failure and
never retries, resets, synthesizes release, restarts the parent or takes master.
Fresh unit names/stage directory preserve all r1 bytes/evidence. They are
/run-only review proposals and require a new explicit visible-run decision.

Regression executes the ACTUAL detach function with CPU-only fake IPC. It
withholds release until role/surface destruction and role-removal sync; enforces
exact request/event order and a live buffer proxy/storage throughout; verifies
early real release, failed release wait and failed first sync. Mocks are not a
Weston simulator or live retirement proof. The actual adapter is compile-only.

The operator must confirm the user is physically watching NOW before the alert
and start. If they are not watching, do not run: previous invisible authorization
or remote approval is insufficient for the requested visible milestone. Success
still requires correct upright frame AND responsive Cog restoration witnessed,
original parent generations/service/socket unchanged, clean kernel delta,
exit0 and all saved software checks. No physical60fps result is implied.
