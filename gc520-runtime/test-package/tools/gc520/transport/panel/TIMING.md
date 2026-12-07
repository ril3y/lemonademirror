# Fixed repeated full-size rotation timing prototype

This is a NEW opt-in benchmark, not the single-submit correctness runner.
One explicit invocation plans17successful jobs:1warm-up +16measured, reusing
the same two owned8,298,496B GEM mappings and the unchanged120-band/1764-word
AR24 CCW packet. Each next job starts only after the preceding fence is known
successful. A failure is NEVER retried; it ends the entire sequence. This
changes the planned job count and needs its own operator review/protocol.

No old panel/small/M0 source file is modified. Build this component explicitly
with Makefile.timing; it is not registered with a service/image/renderer.
Neither target binary nor its help is ever run by a build/check rule.

## What the numbers mean

CLOCK_MONOTONIC timestamps bracket GEM_SUBMIT and successful fence/status
observation. Samples record before-submit, after-ioctl-return and after-known-
completion timestamps; latency=completion-start. Completion intervals also
include retiring the old fence, rebuilding the packet and host scheduling.
These are HOST-OBSERVED wall latencies, NOT isolated GPU hardware timestamps.
The ioctl itself may block; the500ms bound applies to the subsequent fence
wait, not necessarily total submit-to-known-completion latency.

Initialization/fill and final full-byte comparisons lie outside the sample
window. The first sample is retained/labeled warm-up; summary min/mean/max
uses the other16. The report exposes every sample so a mean cannot hide a
spike. Synthetic clocks in fake tests are explicitly not device performance.

This serial burst uses unchanged content and the same buffers. It includes
co-tenant load and scheduling overhead, may warm MMU/cache state, does not
queue multiple jobs concurrently, and is too short to establish thermal or
sustained behavior. A slow sample is not a proven GPU hardware ceiling. A
fast burst is not proof of60fps video/composition/presentation. The saved
analyzer compares the observations against16,666,667ns as a rotation-only
budget annotation, not an end-to-end pass or hardware frame counter.

All17fences must succeed. Full source/target comparisons are performed ONCE
AFTER the last completion, using the unchanged streaming comparison. They
check every byte and all guards, but do NOT inspect every intermediate frame.
The JSON explicitly sets intermediate_pixels_checked=false, presentation_
measured=false, gpu_hardware_time=false and gpu_qualified=false.

## Leases, bounds and failure policy

The exact13-feature/customer0 gate, fixed owned layout, cached CPU epochs,
implicit sync, kernel relocations and500ms finite fence/status1 rule remain.
The qualified encoder is called again only after each known completion,
resetting address operands/presumed hints from the immutable frame/bindings.
The preceding fence fd is retired before the next attempt. No buffer is
reinitialized or CPU-accessed between GPU jobs.

The sequence has a6s absolute budget after setup; each wait is bounded by
both500ms and the remaining sequence budget. A12s outer watchdog is proposed.
None of these can prove cancellation of a blocked kernel call or GPU job.

A submit/wait/status/clock uncertainty before known completion quarantines
both live BO leases; no subsequent job, readback, unmap, GEM_CLOSE or reset.
Already retired predecessor fences remain closed; the current uncertain job's
leases are retained. Cleanup still refuses attempted/in-flight/quarantined
contexts. Process exit is reference release, not GPU cancellation.

A failure AFTER known completion (including timestamp or old-fence retirement
failure, or a known-completion sequence-budget expiry) stops without another
submit and may safely clean up. No automatic resume or partial-series pass.
Counters distinguish submit attempts, successful known completions and fully
recorded samples. A failed final comparison or cleanup invalidates the run,
even if timings are present for diagnosis.

## Offline checks

The existing packet/geometry code is byte-identical. The fake checks the full
literal1764-word golden and all word mutations. It models the deterministic
idempotent result once, checks every planned submit, and supplies synthetic
clock increments. After each retired fence it deliberately corrupts scratch
presumed/address words to prove the next packet is rebuilt; this is test
injection, not a claim that the kernel mutates those userspace fields.

Every callback failure is injected over the complete17-job lifecycle. Ten
uncertainty modes are tested at jobs1,9,17, with no following submit/readback
or lease teardown. Backward/overflowing clocks, post-known-completion errors,
sequence expiry, corrupted guards/source/target, profile refusal and bounded
JSON are covered. A valid sequence above the16.7ms annotation remains valid
data, rather than being relabeled a transport failure or hidden.

Makefile.timing's checker refuses non-native ELF before binfmt, device
basenames and device/loader imports. ARM files are compile/link only. A saved
result checker verifies all timestamp equations/order/counts and recomputes
the16-sample summary; health/exit/ELF/session evidence remains external.
