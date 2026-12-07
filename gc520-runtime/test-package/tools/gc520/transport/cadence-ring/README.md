# Cadence core: host-only foundation

Separate vc_* API for exactly333 frame leases,32 warmup +300 measured (indices
32..331) +final diagnostic332. Only indices0 and332 run CPU snapshots/reference/
CRC/byte/guard checks. Measured frames explicitly leave pixel_match and source_
unchanged FALSE, CRCs0, diagnostic clocks0: unchecked is never labelled exact.
No runtime flag or CLI can turn the full33-frame checker into this path.

Same one render namespace, two persistent mxsfb targets, transient source import,
1774-word packet, exact customer0/13-word profile, finite known fence discipline.
Only metadata/validate/import/build before slot release; no CPU source map is
needed by this core on measured frames. Draw refuses CONSUMER until actual release.
Known fence permits source import/fence/sample retirement. Every uncertain submit/
fence retains both targets and source with no cleanup/retry/reset. Consumer release
association belongs to a future Wayland adapter, not these GPU records.

Nonblocking acquire may return EAGAIN ONLY with no fd/sample/lease acquired; core
clears acquisition-attempt ownership in that one case. An EAGAIN plus fd is protocol
failure, then idempotent release during safe cleanup. Acquisition attempts have
an overflow guard. A future provider must make no blocking pull/state wait/CPU
mmap/hash in the measured path and must enforce the no-lease EAGAIN contract.
A future client must poll/pump events under finite bounds, not busy spin.

2200 native and2200 ASan/UBSan assertions cover333 lease turns, zero measured
readback calls, two diagnostic pairs only, both diagnostic and measured callback
fault sweeps, acquire-not-ready/partial/overflow, profile/aliases/guards/uncertain
fence retention and release-only reuse. ARM64 objects compile with pinned UAPI
assertions. Fakes copy oracle bytes, so this is policy proof only, not GPU math.
No actual device/client/provider is supplied by this foundation, no executable
hardware handoff, no presentation or60fps qualification. Real case2 adapter next.
