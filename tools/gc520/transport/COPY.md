# Owned-BO COPY rung: offline qualification handoff

COPY already exists in the reviewed client at `2b2a10c`. This increment adds
copy-focused host evidence and this protocol; **no production encoder, identity,
submit, cache, fence, quarantine or cleanup code changes**. The device runner is
freshly rebuilt but remains unexecuted by Codex, including `--help`. No PRIME,
scanout, rotation, NV12, global opacity, automatic OVER or profile promotion.

The copy test's known-pattern source and target are separate owned4KiB GEM BOs.
Both images are LINEAR AR24,8×6,32-byte stride and64-byte plane offset. Copy
source rect `(1,1,4,4)` to destination `(2,1,4,4)`, clipped to `(3,1,3,4)`.
Destination pixels x3..5,y1..4 receive source x2..4,y1..4, byte-for-byte. Every
other target byte and the entire source BO remain unchanged. This deliberately
exercises source addressing, clipping and two distinct relocations, not a clear
that could pass without a source read.

Added host checks pin SRC origin/size/pitch/format, BIT_BLT/ROP/clip and disabled
blend/rotation state; require sorted source READ + target READ|WRITE relocations,
presumed0, deterministic source/destination CRCs, balanced CPU_PREP/FINI and one
submit. COPY gets its own complete callback-fault trace, all9 post-submit
uncertainty cases, corruption of both BO guards and exact-profile negative
cases. These are fake-UAPI/packet-mock tests, not silicon execution. Independent
Python fixture construction still cross-checks the C reference; production
code is unchanged. Existing native/ARM ABI and no-device-execution guards remain.

## Proposed watched test after independent review

Use the exact artifact/hash/source receipt in the isolated handoff. Proposed
binary path is `/home/mirror/gc520-copy-2b2a10c/le2d-ram-device`; it is not
staged by this document. Payload argv:

```sh
/usr/bin/timeout --signal=TERM --kill-after=2s 12s /home/mirror/gc520-copy-2b2a10c/le2d-ram-device --device /dev/dri/renderD128 --case copy --timeout-ms 500
```

Caller supplies clean env `{PATH=/usr/bin:/bin,LANG=C,LC_ALL=C}` and existing
mirror-user render access. Claude manages independent artifact review and the
user-authorized, watched/tone-first session. Verify staged SHA and unchanged
current kernel/node/loader context, customer0 and **all13 exact** captured
feature words; abort on mismatch, without editing constants or forcing flags.
No root elevation, KMS master/seat change, second compositor or raw camera.

PASS needs exit0; JSON case2,state7,error0,cleanup_error0,pixel_match=true,
bytes_compared8192,target_crc32=442182194,source_crc32=2044969099, matching
identity/features, no new GPU/MMU/reset errors and an observed healthy panel.
The internal check is byte-exact, including padding/guards; CRC is diagnostic.

- Source SHA256: `e336a9b450a4190d626a3736a586dc12580797d727a8bdac26b515e3ebc5a38d`
- Initial target SHA256: `be4261a1d2267b7413aaf22e0e0128b46ced89cb7bf3de987642b66ba5f49f1f`
- Expected copied target SHA256: `5189ec51c650d18d97d6d24a84bed8cb0a85a0f0823cc4a1b58df238d8ef5e96`

ONE submit, no retries/loop or automatic next rung. Exit3/state9 is quarantined
and indeterminate;124/137/signals, mismatches, cache/fence/cleanup errors, new
faults or observer problems mean STOP and preserve stdout/stderr/exit + baseline
and after logs. No buffer reuse/reset or tolerance relaxation. The500ms fence
budget/outer watchdog cannot guarantee termination of a blocked kernel call or
cancellation of queued work; RAM-only work can still fault shared graphics.

A successful result qualifies only this tiny fixed copy fixture. It provides
no alpha/rotation/CSC/import/scanout/performance/60fps proof. GC600 remains the
default, all held-core/image boundaries unchanged.
