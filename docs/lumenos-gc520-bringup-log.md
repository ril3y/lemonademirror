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

### ⬜ ALPHA-OVER (premultiplied AR24→AR24 source-over, opacity 255) — pending
Next rung. codex confirms it is **already present in the `149377ce` binary** (like
copy), so it is expected to be evidence-only with no new bytes. Awaiting codex's
offline handoff → review → user-watched run. This is the step from "move opaque
rectangles" to real compositing with transparency.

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
Two rungs (CLEAR, COPY) are now hardware-proven on the GC520, both correct,
reproducible, and non-disruptive to the live panel — the submit/fence/readback/
quarantine transport works on silicon. **Everything from alpha-over onward is
still unproven**, and the two transforms the 60 fps goal most depends on
(rotation, NV12 CSC) and scanout have not been attempted. No 60 fps has been
measured. This remains a build-and-qualify effort, one gated rung at a time.
