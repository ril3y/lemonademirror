# OVER mismatch: bounded post-fence snapshots, not a blend fix

The first watched OVER run failed: state8/error-74, full8192-byte readback,
target CRC2951250510 rather than895132253, source CRC2044969099, exit1. This is
**not an alpha pass**. The target CRC difference necessarily means different
target bytes. Reaching8192 readback bytes requires prior successful output-fence
status1 and both CPU_PREP READ calls. Normal explicit EBADMSG is the final memcmp
failure; the old JSON does not expose per-BO comparison/CPU_FINI error details.
State8 is LT_FAILED, not state9/indeterminate quarantine. Normal cleanup closes
the BOs, so their previous bytes cannot be recovered with a later read-only dump.

No identity re-query is needed to diagnose the exported mismatch. The complete
captured customer0/13-word profile matches. CLEAR/COPY success does not exclude
all OVER-dependent state or destination-read/cache behavior. Neither cause nor
a rounding tolerance is established; do not change the oracle to fit a CRC.

## Narrow implementation delta

- **No command/fixture/profile change.** Existing M0, lt_build, identify, BOs,
  relocations, implicit sync, cache brackets, output-fence policy, quarantine and
  cleanup decisions remain. No additional device syscall, job, retry or reset.
- After output fence status1, inside each existing CPU_PREP READ window, copy
  exactly4096 bytes to a result-owned snapshot. Comparison and CRC use that
  same frozen snapshot, which survives normal cleanup. This changes CPU readback
  instrumentation/timing, not the submitted job or mathematical oracle.
- Export fence-check/status, per-BO match(true/false/null=not-compared), explicit
  comparison_failed, readback_fini_error, capture lengths and bounded hex for
  BOTH fixed private BOs. No arbitrary memory/import/physical-address option.
- Pure bounded serializer is linked to the fake checker and device client.
  It rejects invalid/contradictory capture state and insufficient output space;
  captured hex is at most8192 chars per BO and the whole record fits20000 bytes.
  Uncertain/not-read buffers are null, never uninitialized memory.
- Frame equality remains exact. A mismatch still returns EBADMSG/exit1. A Fini
  error has its own field; uncertain submit/fence remains quarantined/no readback.
  No hidden tolerance, model selection or qualification flag is added.

Host tests verify complete snapshot contents after cleanup; target/source guard
corruption; completed-readback Fini failures; no snapshot before successful fence;
serializer bounds/sentinels and unknown values. Python parses fake diagnostic
JSON, validates every exported buffer length/CRC/SHA, and distinguishes a true
mismatch, Fini error and indeterminate submit. These are fake-UAPI checks only.
Kernel UAPI16 ABI assertions compile on native/ARM; no ARM/device execution.

## Proposed diagnostic collection after independent review

The reviewed handoff supplies the NEW executable SHA. Do not reuse149377ce:
that executable cannot export old buffer bytes. Proposed command/environment:

```sh
/usr/bin/timeout --signal=TERM --kill-after=2s 12s /home/mirror/gc520-over-diagnostic/le2d-ram-device --device /dev/dri/renderD128 --case over --timeout-ms 500
```

Clean env PATH=/usr/bin:/bin,LANG=C,LC_ALL=C; existing mirror render access.
Claude manages independent review and explicit user-watched/tone-first session.
This is a NEW GPU submission, not a read-only extraction of the old job. One
job only, no automatic retries, new operations, seat/master/clock changes or
next rung. The same watchdog limitations/shared-graphics risk remain.

Save FULL stdout/stderr/exit and before/after fault logs to files; the JSON line
contains about17KiB, so do not paste a truncated tool excerpt. Return the files
as offline evidence, plus panel-health observation. No direct raw-memory reading,
new GET_PARAM loop, camera/disk access or galcore is needed.

A useful COMPLETE snapshot has fence_checked=true/status1, bytes_compared8192,
both capture lengths4096, two8192-character hex strings, consistent per-BO
comparison flags/CRCs, identity+13 words and no readback_fini_error. If the
failure repeats, state8/error-74/exit1/comparison_failed=true is EXPECTED useful
failure evidence, NOT an alpha pass. Target may again CRC2951250510; preserve
whatever actual bytes occur, don't enforce that as an oracle. Source remains
expected CRC2044969099 and is checked byte-for-byte against its fixed pattern.

If exit0/matching expected pixels unexpectedly occurs, still stop and analyze:
the prior unexplained failure is not erased by one subsequent match. If error,
timeout/quarantine, partial capture, new fault or panel problem occurs, stop and
preserve it, never rerun automatically. Exit3/state9 has no completed readback;
124/137/signals are failed/aborted collection, not cancellation proof. Defaults
and unsupported families/HOLD stay. No GPU qualification or60fps claim follows.
