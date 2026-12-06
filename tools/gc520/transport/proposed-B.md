# Proposed first B command — for review, NOT execution approval

None of these device commands has been run. No session is armed by this file.
After A1 review, Claude schedules the user-watched session, announces the GPU
work/tone before it starts, confirms current kernel/driver identity and renderer
workload, and captures the baseline GPU/MMU/reset logs. No second compositor,
raw camera stream, KMS master, output mode or eMMC action is needed.

Build the ARM64 binary **offline**, freeze its SHA256 and ELF dependencies, then
stage the approved bytes as an ordinary user file. The original customer204 executable is obsolete for this observed unit; use
the separately reviewed observed-profile revision and NEW binary hash.
Confirm the exact current
render fd mapping/permissions and expected GC520 identity. This code refuses any
identity mismatch; preserve that result rather than changing constants live.
Review current dirty-driver provenance and target loader compatibility before
submission; the version string alone is insufficient.

One initial case, with the binary in the staged working directory:

```sh
timeout --signal=TERM --kill-after=2s 12s ./le2d-ram-device --device /dev/dri/renderD128 --case clear --timeout-ms 500
```

The runner allocates exactly two4096-byte owned BOs, emits one small draw and
submits ONCE. The500ms bound is the fence-wait budget, not a hard bound on all
kernel calls. CPU_PREP uses absolute deadlines (setup5s, readback1s); the outer
watchdog is another bound attempt, not proof it can terminate an uninterruptible
kernel task or cancel GPU work. Exit124/137 is never a pass or permission to retry.

A correct case must exit0 and report state7 (RETIRED), error0, cleanup_error0,
pixel_match=true, bytes_compared8192, expected exact GC520 identity/effective
features, target/source CRCs matching `fixture-identities.json`, and no new
GPU/MMU/reset errors. CRCs are diagnostics; the internal check compares every
byte, including untouched pixels/padding/guards. User observes whether existing
graphics remains healthy. Keep stdout/stderr/exit code and baseline->after logs.

Stop on any mismatch, driver error, clock/cache/fence failure or timeout. Exit3 /
state9 is QUARANTINED, explicitly indeterminate: buffers are never reused in that
context, and process exit is not cancellation. Do not automatically continue.

Only after the clear result/logs are reviewed, separate approved case commands
use the identical bounded invocation with `--case copy`, then `--case over`.
The latter tests premultiplied AR24 alpha with opacity255, including0/1/127/128/
254/255 values over translucent targets. Neither command introduces rotation,
NV12, import, scanout or a60fps claim. Byte tolerance changes need review; no
automatic rounding relaxation. Fixture source/initial/expected SHA256s and CRCs
are in `fixture-identities.json` and independently reconstructed in Python.
