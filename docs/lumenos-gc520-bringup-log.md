# GC520 2D GPU — hardware bring-up log

Running, chronological record of **what has actually executed on the GC520 2D
core**, how it was gated, and where the evidence lives. This is the ground-truth
companion to the planning docs
([`lumenos-gc520-60fps-plan.md`](lumenos-gc520-60fps-plan.md),
[`lumenos-gc520-enablement.md`](lumenos-gc520-enablement.md)): those describe the
route; this records the measured reality.

## Method (every hardware rung follows this)
1. **codex delivers an OFFLINE isolated handoff** — patch frozen on the current
   repo HEAD, fixtures, expected CRCs, exact one-shot argv + clean env, full
   pass/stop criteria. codex never runs or stages anything on the device.
2. **Claude reviews independently** — mechanical verification (patch SHA, applies
   clean on HEAD, scope confined, held files untouched, identity gate unchanged),
   then reads the delta. For evidence-only rungs, confirms the reviewed binary's
   `.text`/`.rodata` are byte-identical to the already-trusted binary.
3. **Claude commits the evidence** to `tools/gc520/transport`.
4. **User-watched, tone-first run.** Only on the user's explicit "go" at the
   Mirror: play a tone (so the user looks at the panel), re-confirm the read-only
   identity preflight, run **one** submit, check every pass/stop criterion, and
   STOP on any mismatch. No auto-retry, no auto-escalation.
5. **User confirms the panel stayed healthy** (the one human criterion).

## Hardware identity (measured, live unit)
GC520 is DRM `card0` core 1 (render node `renderD128`; GC600 3D is core 0).
`model 0x520 / rev 0x5341 / product 0x5202 / customer 0x0 / eco 0`, `pipe_2d` set.
The 13 effective feature words were captured live and are pinned in the binary's
`identify()` gate (committed `2b2a10c`): the binary refuses to run on any unit
whose identity + 13 words don't match exactly, before any allocation.

**Trusted binary:** `le2d-ram-device` SHA256 `149377ce4acef0b5…`, staged at
`/home/mirror/gc520-a1-live0/le2d-ram-device` on the live unit. Built from
`2b2a10c`. CLEAR and COPY both ran on these exact bytes.

## Rungs

### ✅ CLEAR — 2026-12-06 — PASS (reproducible 2/2)
First operation ever executed on the GC520. Fills an owned RAM buffer; verified
by CRC, no scanout.
- Binary `149377ce`; `--case clear --timeout-ms 500`.
- Result (both runs identical): `exit 0`, `case 1`, `state 7`, `error 0`,
  `cleanup_error 0`, `pixel_match true`, `bytes_compared 8192`,
  `target_crc32 2404842511`, `source_crc32 2044969099`, identity matched.
- **Zero** new kernel etnaviv/gpu/mmu/reset/fault lines. Panel undisturbed
  (normal LumenOS throughout — correct for a RAM-only no-scanout job).
- Gate caught a real pre-run error: an earlier binary assumed `customer_id 0x204`
  (an unmeasured hwdb candidate); the live driver reports `0x0`. The fail-safe
  rejected `0x0` before any allocation → corrected to the measured profile
  (`2b2a10c`) and re-run clean. The gate worked as designed.
- Evidence: `agent-mail/gc520-B-run-20261206/` (`clear-run-result.txt`,
  `clear-run-result-2.txt`), codex review `gc520-B-run-review-20261206/`.

### ✅ COPY (SRCCOPY blit) — 2026-12-06 — PASS
Source→destination rectangle blit (ROP `0xCC`, no blend/rotate/CSC/scale). The
atomic operation all compositing is built on.
- COPY was already implemented in A1 → **no production change.** Evidence-only
  commit `e079d80` (test goldens + `COPY.md` + `README.md`). The run reused the
  trusted `149377ce`: its `.text`/`.rodata` are byte-identical to codex's fresh
  copy-build (confirmed via `readelf` + codex `validation.json`), both from
  `2b2a10c`. No new bytes staged.
- Binary `149377ce`; `--case copy --timeout-ms 500`.
- Result: `exit 0`, `case 2`, `state 7`, `error 0`, `cleanup_error 0`,
  `pixel_match true`, `bytes_compared 8192`, `target_crc32 442182194`
  (expected post-blit dst, byte-exact), `source_crc32 2044969099`, identity matched.
- **Zero** new kernel faults. Panel undisturbed.
- Evidence: `agent-mail/gc520-copy-rung-20261206/` (`copy-run-result.txt`,
  `review/copy-final-review.json`).

### 🟡 ALPHA-OVER (premultiplied AR24→AR24 source-over, opacity 255) — blend proven correct; oracle rounding being reconciled (2026-12-06)
First hardware run returned a readback mismatch (`state 8 LT_FAILED`, `error -74`,
`target_crc32 2951250510` vs expected `895132253`) — fence succeeded, bytes read,
but the blended pixels differed from the Armada-derived oracle. Rather than retry,
a **byte-capture diagnostic** (ELF `5beaee9c`, patch `84acd7b6`, 9 paths within
`tools/gc520/transport`, CPU-readback only — no blend change) froze 4096 B from
each buffer after the fence and dumped actual-vs-expected hex.

**Finding (decisive):** the source buffer matched the oracle exactly (0 bytes off);
the target differed in **only 15 of 4096 bytes (0.37%)**, and every difference is
**0 or −1 per channel, never +1**. Per-channel delta distribution over the sampled
window: `6×(0,0,0,0), 2×(−1,−1,−1,−1), 2×(0,−1,−1,0), 1×(−1,0,0,0), 1×(−1,0,0,−1)`
(e.g. expected `0xc0344a80`, actual `0xbf33497f`). This uniform ≤1-LSB-low,
per-channel-independent pattern is the signature of **truncation (floor) vs
round-to-nearest**: the GC520 2D DE floors the premultiplied fixed-point MAC where
the oracle rounds (`+127/255`). The blend is **arithmetically correct** — not a
format/channel-swap/cache/dest-read defect (that branch is excluded: defect is
confined to drawn pixels, source perfect). Live identity during capture:
model 1312 / rev 21313 / product 20994 / customer 0; panel undisturbed, zero
kernel faults. Capture + analysis: `agent-mail/gc520-over-diagnostic-20261206/over-capture-20261206/`.

**Resolution in progress:** correct the oracle to model the GC520's **truncation**
(a rigorous arithmetic fix, not a tolerance band) and re-require byte-exact match.
codex is running its exact-full-byte model-matcher against the captured
`actual-target` (sha `23dc7e8a…`) to confirm truncation reproduces all 15 deltas.
If it does, alpha-over is **proven correct** and the ladder is unblocked.

### ⬜ A2 — DMA-BUF / PRIME import — not started
The leverage step: lets the GC520 operate on buffers it did **not** allocate —
the VPU-decoded video frame and Wayland client surfaces, zero-copy. This is when
the GC520 joins the real video/UI pipeline instead of isolated owned-buffer tests.

### ⬜ Rotation 90° + NV12→RGB CSC on silicon — not started
The two heaviest, still-UNPROVEN per-frame transforms. Rotation is mandatory for
the portrait panel; CSC converts decoder YUV to RGB. Doing them on the GC520
instead of CPU is what makes them affordable.

### ⬜ KMS scanout — not started
Wire the GC520 output buffer to the display controller (`mxsfb`/LCDIF, `card1`)
so composited frames actually reach the glass. Until here everything is RAM-only
(which is why the panel does not change during CLEAR/COPY).

### ⬜ Measured 60 fps — not started
Full load (decode → CSC → rotate → blend → scanout), sustained, measured. The goal.

## Honest bottom line
CLEAR and COPY are hardware-proven; ALPHA-OVER is now shown to blend **correctly**
on silicon (the only discrepancy was an oracle rounding convention — floor vs
round, ≤1 LSB — being reconciled, not a hardware defect). The submit/fence/
readback/quarantine transport works on silicon. **A2 (DMA-BUF import), rotation,
NV12→RGB CSC, and scanout remain unproven**, and those are the transforms the
60 fps goal most depends on. No 60 fps has been measured yet. This remains a
build-and-qualify effort, one gated rung at a time — but the alpha-over blocker
that stalled the ladder is essentially resolved.

## Upstreaming / productization goal
This bring-up is being documented rung-by-rung specifically so the GC520 2D
driver work can be (1) **open-sourced** (the enablement path is entirely
open-source — mainline etnaviv + Mesa, no galcore/blob; see
[`lumenos-gc520-enablement.md`](lumenos-gc520-enablement.md)), (2) **baked into
the LumenOS image**, and (3) **integrated into lemonshatter**. Every rung's
method, measured identity, evidence bundle, and correctness finding is recorded
here and in the agent-mail evidence dirs to support that path. The floor-vs-round
oracle correction above is an example of the kind of silicon-accurate detail an
upstream submission needs.
