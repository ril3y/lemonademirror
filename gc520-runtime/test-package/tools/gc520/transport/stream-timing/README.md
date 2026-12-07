# Retained-target fresh-frame host timing proposal

This isolated opt-in experiment holds one etnaviv render fd and one owned
cached AR24 target/mapping for the same 32 distinct all-IDR decoded frames.
One G1 decoder/pool remains live. Every source is described and validated by
the unchanged stream provider, imported on the retained render fd, submitted
once through the unchanged 1774-word CSC+CCW builder, then closed/released only
after a successful known fence. No source-import cache or overlapping jobs.

Frames0 and31 retain complete source SHA checks before/after, CPU reference,
target pixels/guards and frozen CRC checks. Frames1..30 omit CPU source reads,
reference generation and target readback. Their pixels are not checked in this
run; the preceding full32 correctness run is separate evidence. The existing
provider still maps each source READ-only without touching it in the middle;
map, describe and state-query overhead belongs to acquisition, not GPU time.

The recorder reports host monotonic acquisition, import/build, submit ioctl,
submit-to-known-fence, retirement and completion intervals. The measured window
is frames1..30. Completion intervals use frames2..30 versus their immediately
preceding middle frame; interval0->1 is excluded because the frame0 diagnostic
occurs after its completion. Setup and endpoint diagnostics are outside these
samples. No interval is a physical panel flip, isolated GPU time, sustained
video throughput, long-GOP/B-frame result or 60fps presentation qualification.

There are exactly32 planned jobs, at most one in flight. There is no retry,
feature override, fallback converter, service/seat/master change or scanout.
The profile is unchanged (actual customer0 plus all13 words); no other core
or buffer layout is accepted. The source sample/duplicate fd remains leased
through a successful fence. The final target compare follows final completion.

An uncertain submit/fence/clock while in flight quarantines the entire current
source/import, retained target/render fd and producer graph. No next frame,
readback, cleanup, pipeline stop or reset follows. Known-complete clock/pixel/
cleanup failures stop further jobs and permit normal teardown. A failed close
is not retried. Failed pipeline stop retains callback userdata until process
exit. Process/watchdog termination is not GPU cancellation evidence.

`make` builds only the native fake. `make check FIXTURE=/absolute/endpoints-nv12.bin`
uses a native ELF/name/import guard and requires the exact pinned6,220,800B
software-decoded first+last reference from the external handoff. It tests
transport/cache/lease/fault policy with fake UAPI, never graphics devices. The
mock fills endpoint target bytes from the CPU prediction to test comparison;
it is not an independent GPU arithmetic model. Explicit `make device` only
compiles/links the runner, including the actual GStreamer/V4L2 adapter, and
never executes it or `--help`.

The handoff's manifest, saved-result checker and hashes define any separately
reviewed watched run. The existing input clip remains at the prior stream32
path; no raw reference is staged. The default compositor, image capabilities
and readiness gates are unchanged. Display-target allocation, presentation
retirement, overlays and sustained panel60 remain subsequent work.
