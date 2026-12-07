# Visible 33-frame readback correction (offline proposal)

Same fully checked 33-frame case; not a cadence benchmark. The old 45 s run
STOPPED after 19 exact ZERO_COPY frames because full scalar WC readback cost
about 2.2 s/frame. The old run remains failed, including its CMA allocation event.

One separately allocated ordinary heap snapshot (8302592 bytes) is filled with
memcpy inside the existing owner READ epoch after the known GPU fence. It is
alias-checked against source snapshots, oracle and both owner maps. CRC, every
byte and head/tail guards are checked from this snapshot, with unchanged oracle.
No GPU command, profile, import, fence, target count or consumer reuse change.
No extra CMA/DMA/GPU buffer. No assumed memcpy bandwidth or 60fps claim.

Each frame records owner_read_begin/end_ns (READ sync + barriers + memcpy),
compare_end_ns (cached CRC + compare), source_snapshot_end_ns (second producer
snapshot), and existing fence/source_retired/commit/presentation/release times.
Clock checks outside the READ epoch cannot strand a successfully opened epoch.
END failure remains a STOP; no false clean completion. The fault sweep covers
all 66 callbacks through setup and a first checked frame.

Unique readback units and stage path prevent accidental reuse of the failed
33-frame launcher. Payload100s, independent105s stop timer, service110s bound,
kill grace10s. The100s bound is a conservative envelope from the OLD observed
33*~2.41s + setup/teardown margin, not a measured new worst-case guarantee.
Known-fence500ms, no retry. Same existing 40f778de 32-AU input, 33rd=AU0.

Clean replacement env additionally enables ONLY the three v4l2codecs allocator/
decoder/H264 debug categories and disables log colors. Preserve complete stderr
and kernel delta. Logging is for this correctness diagnostic, not measured60fps.
CMA allocator caller is unresolved: collect allocation counts/renegotiation logs,
never call a repeated CMA failure a clean PASS. No third target, pool shrinking,
clock changes, live kernel changes or automatic next case.

Private fullscreen surface on existing Weston only. Fresh user decision and
physically watching before verified alert/LOOK NOW/start. Same original process
identity/socket/seat/output/profile gates. Same role-before-release teardown,
both actual wl_buffer.release events before backing cleanup; independent timer
stops ONLY this demo. Actual restored/visible UI requires observer confirmation.
No adapter, launcher, device, decoder or Wayland execution occurred here.
