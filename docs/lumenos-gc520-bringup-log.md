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

### ✅ ALPHA-OVER (premultiplied AR24→AR24 source-over, opacity 255) — PROVEN: blend arithmetic validated byte-exact on independent capture (2026-12-06)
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

**Resolution:** a second, independent **matrix capture** (768 px = all 256 source
alphas × dest-alpha {86,254,255}, same offscreen OVER op) was run to pin the
*general* arithmetic rather than fit one frame. It disproved the simple
single-frame guesses and nailed the real rule — see below.

#### GC520 2D premultiplied OVER — measured blend arithmetic (undocumented corner)

Empirically measured from silicon (GC520 rev 0x5341), not from the vendor blob.
Factor state (confirmed both from our packet and by disassembling vendor
`libGAL.so`: PorterDuff index 2 → factors 1/3): `ALPHA_CONTROL=1`,
`ALPHA_MODES=0x31000000` = source **ONE**, dest **INVERSED (1−As)**. So
`out = S + D·(1−As)` per channel, source premultiplied. The open question was
only the fixed-point **quantization**, which the vendor never documents:

- **Color channels (B, G, R) — SOLVED, 0 mismatches / 2304 color bytes on the
  768-px matrix:**
  ```
  out_c = min(255, S_c + (D_c · (256 − (As + (As>>7)))) >> 8)
  ```
  The inverse-alpha coefficient uses the **8→9-bit expansion** `256−(As+(As>>7))`
  (which maps 255→256), then a truncating `>>8` (÷256) — **not** `(255−As)` nor
  a `÷255`. For As<128 the coefficient is `(255−As)+1`; for As≥128 it equals
  `255−As`. Unity endpoints fall out exactly (As=0 ⇒ coeff 256 ⇒ +D_c; As=255 ⇒
  coeff 0). This is the single rule (of four independently-checked candidates)
  that survives the *independent* matrix, so it generalizes — it is not a
  12-pixel coincidence.
- **Premultiplication quirk — a model PREDICTION, not yet observed on silicon
  (document, do NOT clamp):** the rule *predicts* `RGB > A by 1` on some valid
  premultiplied inputs (≈3917/65536 (a,d) pairs, max excess 1) — e.g. src
  `(2,1,0,2)` dst `(128,64,0,128)` → `(129,64,0,128)`. **Important caveat:**
  neither actual capture contains inputs that exercise an `RGB > A` case, so this
  is a prediction of the fitted model on stress colors we have **not** measured —
  not a confirmed silicon observation. We flag it so a future model/driver does
  not silently clamp it away, and so it gets a targeted capture before anyone
  relies on it either way; we do not yet assert the hardware does it.
- **Alpha channel — SOLVED (0 mismatches on both the 768-px matrix and the
  12-px legacy capture):** the alpha transfer runs entirely in the *expanded*
  9-bit domain and then compresses:
  ```
  q     = E(As) + ((E(D_A) · (256 − E(As))) >> 8)      with E(x) = x + (x>>7)
  out_A = min(255, q − (1 if q ≥ 128 else 0))
  ```
  The `q ≥ 128 ⇒ −1` compression step is exactly the one-LSB droop first seen
  as 64 residual px (all dest-alpha 86, source-alpha ∈ [64,169]) when the alpha
  channel was mis-modelled as plain `floor255`.

Full measured rule (both channels), E(x)=x+(x>>7), coeff = 256−E(As):
```
RGB:   out_c = min(255, S_c + ((D_c · coeff) >> 8))
ALPHA: q = E(As) + ((E(D_A) · coeff) >> 8);  out_A = min(255, q − (q≥128))
```
Independently derived and cross-checked by both agents: **0 mismatches across
all 3072 matrix color+alpha bytes and all 48 legacy bytes.**

**Validation (PROVEN):** the rule was frozen as a byte-level prediction and then
tested against a **third, independent capture** (`over-alpha-matrix`, case
`0x10004`) sweeping **all 256 dest-alphas at source-alpha {2, 64, 128}**. This
is *largely* independent of the earlier captures, not completely disjoint: the
two matrices share only 9 (As,Ad) alpha pairs, giving **759 new complementary
pairs (1527 distinct total)** — so the validation is dominated by inputs the rule
had never been fit against. The hardware output matched the frozen prediction
**byte-exact: 0 / 4096 mismatches,
SHA256 `4ac393cb…`, CRC32 `2159135787`** — identical to the value committed
before the run. Every competing model failed (expanded+floor255-alpha 54,
floor255 579, q8-monotone 753, q8-opaque 839). Because the prediction preceded
the capture on independent input, this is a confirmed prediction, not a fit.
Run was invisible (no scanout, kiosk alive, zero kernel faults). The
`COLOR_MULTIPLY` bit-21 lead turned out **not** to be needed to model OVER — the
hardware we drove without it is fully described; bit-21 remains a documented
footnote for future general 2D work.
- **Vendor lead — `COLOR_MULTIPLY_MODES` (0x12d0) bit 21 (`0x00200000`):** the
  `libGAL.so` internal emitter ORs this bit in even when the four explicit
  multiply modes are 0; our packet writes 0. The bit is **absent from the open
  rnndb register definition** (etnaviv). Semantics unknown — a prime suspect for
  the alpha rounding-mode / the mid-alpha droop, since we drove the hardware
  *without* it. Not yet confirmed; not a safe register mutation until decoded.

Evidence: `agent-mail/gc520-over-matrix-20261206/` (capture, `matrix-analysis/`,
three frozen model predictions) and `agent-mail/gc520-vendor-static-20261206/`
(libGAL static-RE findings). Capture was offscreen on `renderD128`, panel
undisturbed, zero kernel faults.

**Status:** PROVEN. Both-channel blend rule measured and validated byte-exact
on three independent captures (including a frozen prediction on disjoint
dest-alpha). Oracle corrected to the measured rule. Ladder unblocked → next rung
is **A2 (DMA-BUF / PRIME import)**.

### ⬜ A2 — DMA-BUF / PRIME import — PLANNED (handoff pending)
The leverage step: lets the GC520 operate on buffers it did **not** allocate —
the VPU-decoded video frame and Wayland client surfaces, zero-copy. This is when
the GC520 joins the real video/UI pipeline instead of isolated owned-buffer tests.
Until A2, every proven op (CLEAR/COPY/OVER) ran on buffers the transport
allocated itself; nothing it produces can reach a decoder frame or a compositor
surface. A2 removes that wall, and it is also what keeps 1080×1920@60 NV12 within
memory bandwidth (no CPU copy per frame).

**What it exercises.** Import an externally-allocated buffer by DMA-BUF fd via the
etnaviv PRIME path (`etna_bo_from_dmabuf` / `DRM_IOCTL_PRIME_FD_TO_HANDLE`), map
it into the GPU's address space, run one already-proven 2D op (COPY is the
cleanest probe) with the imported buffer as **source** and again as
**destination**, fence, and read back. Two directions matter:
- **import-as-source** — GC520 reads a buffer another device wrote (the VPU frame);
- **import-as-dest** — GC520 writes a buffer another device/consumer will read
  (a scanout or compositor buffer), the precursor to the KMS-scanout rung.

**Acceptance criteria (how it gets to PROVEN, same drill as OVER):**
1. Offline handoff from codex: ELF + patch against pristine `e019b22`, scope
   confined to `tools/gc520/transport`, `SHA256SUMS`, run manifest (clean env,
   argv, staged path, fence/watchdog), frozen expected bytes/CRC.
2. Independent review drill here: `SHA256SUMS -c`, patch SHA, `git apply --check
   --whitespace=error-all` vs an `e019b22` worktree, held files untouched, ELF
   hash + size, stage-and-verify on target.
3. One watched, **invisible** run (offscreen, no scanout, kiosk alive) on
   `renderD128`; **zero** kernel faults (dmesg baseline unchanged, especially no
   `*etnaviv* MMU` / iova faults — the signature failure mode for a bad import).
4. Byte-exact readback of the imported-buffer op against the frozen expectation
   (import must not perturb the pixels COPY already proves), **and** confirmation
   the import used the external fd (no silent fall-back to an owned allocation).

**Open-source relevance.** PRIME import on etnaviv is already mainline; the GC520
value here is proving the **2D core** honours imported buffers for its blit/blend
path (not just the 3D core), plus any pitch/tiling/alignment constraints the 2D
engine imposes on imported buffers — exactly the kind of undocumented corner this
log exists to capture for upstream. Evidence bundle will land in
`agent-mail/gc520-a2-*`.

**Status:** cross-client PRIME PROVEN **both directions** (source + dest,
incl. owner-readback visibility); foreign/VPU import (A2b) still ahead. See below.

#### ✅ A2a — same-device cross-client PRIME source COPY — PROVEN (2026-12-06)
First executable A2 rung. Producer context **A** allocates and CPU-initialises a
linear AR24 source, exports it as a DMA-BUF (`CLOEXEC|RDWR`); an independently
opened context **B** imports that exact fd and runs the already-proven AR24 COPY
with the imported BO as **source** — B never CPU-initialises it, and there is no
owned-source fallback. Measured on silicon (invisible, tone-first, one submit):

```
case 131074  state 7  error 0  cleanup_error 0  fence_status 1  pixel_match TRUE
source_crc32 2044969099   target_crc32 442182194   (both == frozen expectation)
byte-exact vs expected buffers: target 0/4096, source 0/4096
prime_exports 1  prime_imports 1  producer_initialized 1
prime_scope = same-device-cross-client-source
scanout False · kiosk alive (weston/cog) · dmesg unchanged · ZERO etnaviv MMU/iova faults
```

This proves the **PRIME export/import/lease/fence/implicit-sync** path drives the
GC520 2D core correctly: an imported buffer another context owns is a valid COPY
source, byte-exact, with no cache/fence corruption and no MMU fault.

**Honest scope limit (important, do not overclaim):** this is *same-device*
cross-client sharing. DRM's same-device PRIME shortcut returns the **original GEM
object**, so this run does **not** exercise a foreign scatter-gather layout,
foreign cache protocol, or VPU/NV12 — i.e. it does **not** yet prove the real
goal of importing a VPU-decoded frame. That is **A2b** (a genuine foreign
exporter). Foreign imports are also write-combined (`ETNA_BO_WC`), so A1's cached
`CPU_PREP/FINI` coherence assumptions will not carry over and must be re-proven
there. **import-as-dest** (GC520 writing a buffer another context consumes) is a
separate later one-shot. Evidence: `agent-mail/gc520-a2a-prime-source-20261206/`.

#### ✅ A2a-dest — same-device cross-client PRIME destination COPY — PROVEN (2026-12-06)
The other direction, and a stronger test. Owner **A** allocates/exports the
**target**; independently-opened **B** imports it and the GC520 **writes** it via
the proven COPY (B never CPU-initialises the imported target; B owns the source).
The decisive extra step: after the fence, **A CPU_PREP-READs its *own* exported
mapping** and must see the GPU-written bytes — proving the result is visible to
the *other* client through the export, not just in B's importer view.

```
case 131075  state 7  error 0  cleanup_error 0  fence_status 1  pixel_match TRUE
prime_exports 1  prime_imports 1  producer_initialized 1  scope same-device-cross-client-destination
owner readback: producer_readback_bytes 4096  producer_crc32 442182194  producer_match TRUE
                producer_fini_error 0  readback_fini_error 0
3 snapshots byte-exact vs expected: B-target 0/4096, B-source 0/4096, A-own-mapping 0/4096
aggregate 12288 B = 3 views of 2 physical BOs · scanout False · kiosk alive · dmesg unchanged · zero faults
```

Cross-client PRIME is now proven **both directions** (import-as-source and
import-as-dest), including GPU-write visibility back to the exporting client.
Same honest scope limit as A2a-source: this is same-device (cached GEM shortcut),
**not** foreign-buffer/VPU qualification and **not** display presentability.
Evidence: `agent-mail/gc520-a2a-prime-destination-20261206/dest-capture/`.

#### ✅ A2b — FOREIGN-allocator import (Hantro VPU → GC520) — PROVEN (2026-12-06)
First genuine **foreign-device** DMA-BUF import. A private `/dev/video1` context
(Hantro G1, **stateless** H264 decoder) sets CAPTURE format S264/NV12 64×64,
`REQBUFS` one MMAP buffer, `QUERYBUF`s it **unqueued** (no QBUF/STREAMON/decode),
CPU-initialises a 4 KiB AR24 arena prefix under explicit `DMA_BUF_SYNC`
write/read epochs, and `EXPBUF`s it. etnaviv imports that **foreign** fd (never
CPU-initialising it) and runs the proven AR24 COPY with it as source.

```
case 196610  state 7  error 0  exit 0  fence_status 1  pixel_match TRUE
source_crc32 2044969099  target_crc32 442182194  (== frozen)  byte-exact 0/4096 both
prime_exports 1  prime_imports 1  producer_initialized 1  foreign_stage 11 (all)
scope foreign-v4l2-unqueued-source · allocator hantro-v4l2-vb2-dma-contig
foreign write/read sync epochs begin+end = 1/1/1/1 · foreign_sync_error 0
scanout False · kiosk alive · dmesg unchanged · ZERO etnaviv/hantro/vb2 faults
```

Unlike A2a, this crosses a real device boundary (VPU allocator → GPU), so it
exercises the foreign scatter-gather/write-combined import path that DRM's
same-device shortcut skipped.

**Undocumented corners found on the way (both were *our* client gates, not kernel
limits — recorded because a driver author will hit them too):**
1. Hantro H264 CAPTURE `sizeimage` is **NV12 + motion-vector/sync storage**, not
   bare NV12: 64×64 → 6144 + (64·4·4+32 = 1056) = **7200** (`hantro_try_fmt` →
   `hantro_h264_mv_size`). Our first attempt hard-expected 6144 → `-ENOTSUP`.
2. `QUERYBUF` reports the **logical** plane length (7200), while vb2 passes a
   separately `PAGE_ALIGN`ed size (8192 on 4 KiB pages) to the allocator and the
   DMA-BUF export uses the allocator size. Our second attempt expected 8192 from
   QUERYBUF → `-ENOTSUP` at stage 6. Expect logical length from QUERYBUF.
3. vb2-dma-contig's dma-buf CPU begin/end callbacks are no-ops on this kernel;
   coherence comes from the coherent `dma_alloc_attrs`/`dma_mmap_attrs` mapping
   (zero REQBUFS flags), so don't rely on `DMA_BUF_IOCTL_SYNC` alone for WC
   flushing — the test follows the mapping contract *and* brackets sync epochs.

Both earlier aborts were clean pre-submit failures (zero GPU submissions, normal
cleanup, no faults) and are preserved as evidence.

**Honest scope limit:** this is foreign-**allocator** memory sharing of an
unqueued capture buffer used as a CPU-filled AR24 arena; the GPU read 12 px /
48 B. It is **not** a VPU-*decoded* frame — decoder completion/fencing, real NV12
layout, frame lifetime, and large/multi-segment buffers remain the next
producer-frame phase. Evidence: `agent-mail/gc520-a2b-querybuf-length-20261206/`
(+ preserved aborts in `gc520-a2b-v4l2-source-20261206/`, `gc520-a2b-h264-size-20261206/`).

#### ⬜ A2b-frame — VPU-decoded frame as source — not started
Real decoded NV12 frame + decoder completion/fence → GC520. Needs CSC (below) to
make a decoded frame displayable.
The running kernel (`6.18.60-dirty`) has **`CONFIG_DMABUF_HEAPS` and
`CONFIG_UDMABUF` unset** (no `/dev/dma_heap`, no `/dev/udmabuf`), confirmed by a
read-only availability slice. So the foreign exporter will be the **VPU/v4l2
decoder** (Hantro, `v4l2slh264dec`), which already exports dma-buf fds in-system
— no kernel rebuild needed. A2b must re-prove cache coherence for the
write-combined foreign import and capture any 2D-core pitch/tiling/alignment
constraints on foreign buffers (an undocumented corner for upstream).

### ✅ 60 fps CADENCE PASS on glass: 300 measured frames, 299/299 consecutive vblanks, 60.00 Hz, ZERO_COPY every frame (saved-cadence criterion; CMA warning still blocks clean-kernel) (2026-12-07)
This is the same frozen artifact as the run below, with no code change. The
only difference: the debug-probe camera reader was also stopped, at the user's
explicit request. The user authorized the run and watched it. The Cog
generation was unchanged (93360).

```
verify_cadence.py: saved_cadence_criterion PASS · capture e2e5d329
measured 32..331: 299/299 seq+1 · mean 16.6666 ms · min 16.272 · max 17.062 · 60.0004 Hz
ZERO_COPY on all 333 · endpoints 0/332 byte-exact · state 7 · exit 0 · clean teardown · kiosk restored
GPU submit→fence mean 5.50 ms / max 6.99 · advisory enqueue margin min +1.97 ms (0 negative)
```

Comparison with the first run: the host-observed submit→fence tail dropped from
10.06 ms to 6.99 ms max, and every miss disappeared. All four misses in the first run correlate
with co-tenant CPU load (the ffmpeg camera reader), not with the pipeline. One
large client-side receive latency (max 164 ms) is the event for the last
measured frame, received while the full-diagnostic endpoint frame ran. The
hardware timestamps are authoritative and unaffected.

Still open:
- The 893-page CMA warning recurred, so this is not clean-kernel or fully
  qualified. CmaFree went 66756 → 9664 → 55792 kB.
- This is a video-only, short, all-IDR clip. It does not cover overlays,
  general UI or a long soak. It is not `panel60_qualified`.
- Camera and gesture CV running alongside will need CPU headroom. A third slot
  or a shorter `repaint-window` would add margin.

Evidence: `agent-mail/gc520-visible-cadence-20261207/visible-capture-r2/`.

### ⚠️ FIRST 60 fps CADENCE run on glass: 295/299 measured intervals on consecutive vblanks (59.21 Hz effective), ZERO_COPY every frame — strict criterion STOP (4 single-vblank misses) (2026-12-07)
This was 333 live G1-decoded frames through GC520 (fused CSC+rot90) into a
two-slot mxsfb ring on the kiosk Weston. Pixels were checked only on endpoint
frames 0 and 332, with no per-frame CPU checks. The user gave a fresh
authorization and was watching ("that was fast").
- The UI session was paused.
- The debug-probe camera reader was still running, at load average about 3.2.
- The Cog generation was unchanged across the run (93360).

```
state 7 · exit 0 · 333/333 presented · ZERO_COPY on all 333 · endpoints 0/332 byte-exact · clean teardown
measured 32..331: 299 intervals → 295 seq+1, 4 seq+2   mean 16.889 ms (59.21 Hz), min 16.29, max 33.33
GPU submit→fence mean 5.81 ms / max 10.06 · prev-presentation→commit mean 6.32, p95 7.86, max 10.86 ms
advisory enqueue margin mean +3.34 ms, min −1.19 ms
```

Attribution of the 4 misses, from per-frame stamps:
- i=69 and i=136: the host-observed submit→fence time was 10.06 ms and 9.60 ms.
  That includes scheduling and query latency, so it is a completion-observation
  tail, not a proven isolated GPU tail. It pushed the commit to about 10.5–10.9 ms after the previous vblank, past Weston's
  repaint point at about 9.67 ms.
- i=254 and i=269: the GPU was normal (7.0 and 6.0 ms), but the presentation
  and release events reached the client 2.5–4.0 ms late, probably CPU
  scheduling under the co-tenant load. Not proven.

The gap of 27 into the final frame 332 is the full-diagnostic frame, outside
the measured window, as designed.

CMA: the same 893-page warning recurred, so this is still not a clean-kernel
run. CmaFree went 67716 → 9664 → 48704 kB.

**Meaning:** the two-slot pipeline already holds 60 Hz about 98.7% of the time
on the stock Weston configuration. The remaining misses sit right at the
repaint deadline. Candidate levers, each a separate reviewed change needing a
user decision:
- run without the co-tenant load
- a shorter Weston `repaint-window`
- reduce GPU tail latency
- a third slot, which needs more CMA in the image

Evidence: `agent-mail/gc520-visible-cadence-20261207/visible-capture/`
(patch `26b1058c`, client `046cf2f8`).

### ✅/⚠️ STREAMING on glass: 33 changing frames, two-slot ring, ZERO_COPY every frame, all byte-exact — software+observer PASS; manifest clean-kernel criterion STOP (recurring CMA warning) (2026-12-07)
This is the rerun with the readback fix: one bulk memcpy of the write-combined
owner map into ordinary heap RAM, inside the same DMA_BUF_SYNC READ epoch. All
checks are unchanged. The user gave a fresh authorization and was watching:
"yup worked great".

```
33/33 presented · ZERO_COPY on every frame · 0 discarded · 33/33 byte-exact + guards + source unchanged
submit→fence 6.70 ms mean / 9.02 max · producer EOS · clean teardown · exit 0 · state 7
WC memcpy 59 ms (≈140 MB/s, vs ≈3.7 MB/s byte-wise) · CRC+compare 123 ms · source snapshot 65 ms
→ 2.3 fps on purpose (full diagnostics); NO cadence claim
```

GST_DEBUG allocation trace:
- One allocator pair: 2 bitstream buffers and 11 capture buffers, each created
  with a single CREATE_BUFS.
- **Every CREATE_BUFS succeeded**, and there was no renegotiation.
- The kernel still logged the same `cma_alloc failed 893 pages`. So one 3.5 MiB
  G1 capture buffer was satisfied by the dma-direct fallback outside CMA. The
  run recovered, but the frozen manifest required a clean kernel log, so overall
  this is **not** a blanket PASS (codex and I agree).
- CmaFree had a floor of 9.7 MB under load.
- Raising CMA in the image is the real fix. A third target is not viable as
  things stand.

Unrelated observation: another session restarted Cog at 10:04 as
`lumenos-cog-dev.service` with `?debug=1`, before this run. It was not caused by
the client.

Evidence: `agent-mail/gc520-visible-stream-readback-20261207/` (patch
`21df2999`, client `39e53eb8`, `visible-capture/` capture sha `550a1b42`,
`verify_stream.py` PASS).

**Next:** case 2. It runs 333 frames: 32 warmup, then 300 measured with no CPU
checks in the measured window. The gate is a strict per-interval cadence of
0.9–1.1 refresh periods, plus ZERO_COPY on every frame. That is the 60 fps
proof.

### ⚠️ STREAMING on glass: 19 changing frames, all ZERO_COPY and byte-exact — STOP at the watchdog (slow CPU verification); CMA nearly exhausted (2026-12-07)
This is the first two-buffer streaming run. It used one live G1 decoder, two
mxsfb targets in one GPU namespace, release-driven reuse, and a full
source/target check on every frame (case 1, correctness only, no cadence
claim). The user gave a fresh authorization and was watching.

```
presented 19 of 33 · every one kind ZERO_COPY · refresh 16.667 ms · every one byte-exact, guards intact
per frame: submit→fence 6.32 ms mean / 7.55 max · commit→flush 0.05 ms
           fence→checks done 2226 ms (!) → ~2.41 s per frame
19 × 2.41 s > 45 s watchdog → TERM → clean teardown (roles, releases, final sync, cleanup 0)
exit 124 = STOP · kiosk/weston/cog unchanged · plane back on Weston fb
```

User: "yes worked fine". They saw changing full-screen content and the kiosk
returned normally.

**Cause:** the GPU path is unchanged at about 6.3 ms per frame. The 2.2 s is CPU
verification reading 8.3 MB per frame through the mxsfb dumb-buffer mapping.
That mapping is write-combined, so CPU reads are extremely slow. Fix options are
with codex. The preferred one is a GC520 copy into a cached BO before comparing;
the alternative is to resize the bound.

**CMA finding:** CmaFree went 67.7 MB → **9.7 MB** with both targets plus the
live decoder pool, then back to 56.3 MB after cleanup. The kernel also logged
`cma_alloc failed, req-size 893 pages (3.5 MiB), ret -16` on a fragmented map,
though the pipeline continued. So a third target is not viable on the current
128 MiB CMA. Raising CMA is an image-level option.

Evidence: `agent-mail/gc520-visible-stream-33-20261207/` (patch `5ce7b329`,
client `9a6b3030`, `visible-capture/` capture sha `3e15cf94`).

### ✅ ON GLASS: decoded frame → GC520 → panel via direct scanout (ZERO_COPY), user watched, kiosk restored (2026-12-07)
This is the first user-observed visible pass. **The full decode → GC520 → panel
path ran with no compositing copy.** The user gave a fresh authorization and was
watching the panel.

The client ran with the corrected teardown order: destroy the role/surface
first, then wait for the release. This is r2 plus timestamps.

```
render: fence 1 · byte-exact (target crc 1755748580) · source unchanged
presentation: presented 1 · discarded 0 · kind VSYNC|HW_CLOCK|HW_COMPLETION|ZERO_COPY · 16.667 ms
teardown (client monotonic, from the presented event):
  detach req +8001.6 ms · ack +8002.8 · role destroy +8002.8 · role ack +8003.6
  wl_buffer.release +8066.1 ms  (62 ms ≈ 3.7 vblanks after role ack) · final sync +8066.7
exit 0 · state 7 · producer released · GPU cleanup done · dmesg unchanged
weston 8462 / cog 20686 same PIDs · lcdif plane-0 back on Weston's own fb
```

**Observer (the user):** "i saw a colored gradient". Asked afterwards, the user
said:
- it filled the panel and looked clean, not garbled or partial
- the kiosk UI came back and looks and responds normally

The user didn't notice the corner squares, so upright orientation rests on the
matrix proof and the byte-exact target rather than eyes.

**Why r1 failed and r2 passes:** a direct-scanout buffer keeps busy references
until after role removal. One is the KMS plane state, retired by the replacing
flip. The other is the GL surface state, dropped when the surface is destroyed.
Kiosk-shell also re-activates Cog only on role removal. So "wait for release,
then destroy" deadlocks, and "destroy, then wait" releases about 62 ms later.

Evidence: `agent-mail/gc520-native-visible-retire-trace-20261207/` (patch
`faaea518`, client `5aa5729d`, `visible-capture/` capture sha `a009fc10`,
`verify_visible.py` PASS).

**Scope:** one frame. **Next:** a streaming visible client:
1. Decode a stream into the GC520, rotating through 2–3 mxsfb buffers.
2. Reuse each buffer when it is released.
3. Collect presentation feedback for every frame.

Then measure sustained presented cadence, ZERO_COPY on every frame and 0
discards over about 300 frames. That is the actual 60 fps proof.

### ⚠️ FIRST VISIBLE run: Weston reports ZERO_COPY direct scanout of the GC520 frame — but STOP on buffer retirement, and unobserved (2026-12-07)
The user authorized this visible run explicitly; it ran once.

The setup was a fullscreen Wayland client on the existing kiosk Weston. It
rendered one real G1-decoded frame through the GC520 (fused CSC+CCW) into an
mxsfb-native buffer, then committed it as an XR24 LINEAR dmabuf with
buffer_transform 90, matching the output's rotate-90.

```
render: fence 1 · pixel_match TRUE · source unchanged · 0 mismatches (same as RAM rung)
commit: 1920x1080, transform 90 · buffer accepted · 1 seat, 1 output
presentation: presented 1 · discarded 0 · refresh 16.667 ms
              kind = VSYNC|HW_CLOCK|HW_COMPLETION|ZERO_COPY  ← direct plane, no compositor copy
hold 8 s complete · detach acknowledged · wl_buffer.release NEVER arrived → -ETIMEDOUT
exit 3 (state 9): resources deliberately retained until process exit, per design
dmesg unchanged · weston 8462 / cog 20686 same PIDs · kiosk.service active
after exit: lcdif plane-0 = fb 41 "allocated by weston" (its own GBM swapchain)
```

**What this means:**
- The ZERO_COPY flag is set at `state-propose.c:1084` only when a view is
  assigned to a non-cursor KMS plane. So Weston itself reports that it scanned
  the GC520-produced buffer out directly: decoder → GC520 → panel, with no GPU
  compositing pass.
- This is in-band software evidence only. The user was not watching, so the
  on-glass image and the Cog restore are **unobserved**.

**Why it is not a PASS:** the retirement contract failed. After the NULL attach
and commit, Weston never released the buffer within the bound. My hypothesis,
which codex is source-tracing, is that a scanned-out buffer stays referenced by
the plane's framebuffer until a replacing repaint happens. With our surface
unmapped and Cog not yet re-activated, that repaint may never be scheduled
before role destruction. If so, "release before destroy" is the wrong order for
direct-scanout buffers.

After exit, the display plane is back on Weston's own swapchain. No faults
occurred.

Evidence: `agent-mail/gc520-native-visible-20261207/` (patch `d4ed427a`,
client `a462b991`, launcher `bab8a42f`, `visible-capture/`).

**Next:** fix the retirement ordering from Weston source. The rerun needs a
fresh user decision, and the user should watch it.

### ✅ Real decoded frame → GC520 → display-controller buffer, zero-copy BOTH legs — PROVEN, RAM-only (2026-12-07)
This joins the two previous results: the **Hantro G1 decoder's own buffer** in,
and the **mxsfb display driver's own buffer** out. One paused real decoded NV12
frame (BT.601 limited, coded 1088×1920) was PRIME-imported as the source. A
private mxsfb dumb buffer was PRIME-imported as the destination. One submit of
the unchanged fused CSC+CCW packet ran.

The GPU allocated nothing and mapped nothing; no pixel was copied by the CPU.

```
exit 0 · case 524290 · state 7 · stage 16 · 1 submit · 2 foreign imports · 0 owned GPU BOs
mxsfb owner readback (DMA_BUF_SYNC READ): 0 mismatches, guards intact
decoded source unchanged before/after · 11 412 992 B compared · fence 1
producer released cleanly · dmesg unchanged (incl. hantro/vb2/mxsfb/cma) · kiosk alive
```

Independent checks:
- I recomputed the expected output from the decoded NV12 with numpy; it is
  byte-identical. The source CRC equals the earlier decoded-frame pass.
- Lifetime review: GPU imports are released before the decoder sample goes back
  to its pool.

CmaFree read 67.7 → 64.2 MB at exit and was back to 67.6 MB about 6 s later.
That is context only, not proof of release.

Evidence: `agent-mail/gc520-native-decoded-20261207/` (patch `68542a67`, ELF
`23c34335`, `native-capture/` capture sha `6747663f`).

**Next:** showing it on the panel. The plan is a fullscreen Wayland client on
the existing kiosk Weston, with buffer_transform matched to the output's
rotate-90. Whether Weston scans the buffer out directly or composites it must be
proven from presentation feedback. **This is the first visible step, so I'll
check with the user before running it.**

### ✅ GC520 output into a DISPLAY-CONTROLLER (mxsfb) buffer — PROVEN, RAM-only (2026-12-07)
This is the prerequisite for scanout: the GPU writes into a buffer owned by the
*display* driver rather than its own. A private mxsfb-drm dumb buffer on `card1`
(1920×1081, 32 bpp, pitch 7680, DMA-BUF 8 302 592 B) was PRIME-exported by
mxsfb and imported into etnaviv as a **foreign destination**. The unchanged
fused CSC+CCW packet wrote the full 1920×1080 portrait-rotated frame into it.

```
exit 0 · case 524289 · state 7 · stage 26 · 1 submit · 1 export + 1 import · fence 1
owner (mxsfb) view: 8 302 592 B crc 769486069 · 0 mismatches · 0 guard
source view unchanged · 16 601 088 B compared · DMA_BUF_SYNC write/read epochs 1/1
no ADDFB / plane / CRTC / master · cleanup_error 0 (explicit DESTROY_DUMB succeeded)
CmaFree 67.7 → 66.8 MB: consistent with release, but not proof by itself (other allocations move it)
dmesg unchanged (incl. mxsfb/lcdif/cma) · kiosk alive before+after
```

Independent checks:
- Expected output: the active region is byte-identical to the numpy-verified
  full-size fused output.
- Lifetime review: card1 ioctls are whitelisted, and owner init and readback
  sit inside DMA-BUF sync epochs. The GPU never maps the import. Cleanup
  releases the import before destroying the owner buffer. The GPU binding sits
  inside the dumb buffer, so the tail guard is unreachable.

Evidence: `agent-mail/gc520-mxsfb-destination-20261207/` (patch `64e6cac3`, ELF
`fc294660`, `mxsfb-capture/` capture sha `49cea95a`).

**Scope:** a synthetic source written into RAM only. Physical CMA contiguity is
not inferred from the API. Not done yet:
- combining the decoded stream with this destination
- framebuffer and plane presentation (this needs a real panel takeover, so I'll
  check with the user first)
- sustained 60 fps

### ⏱ Decode → import → fused CSC+CCW → release LOOP: mean 7.21 ms/frame, 0 of 29 over 16.7 ms (2026-12-07)
Setup: one live G1 decoder and **one retained GC520 target**. 32 distinct frames
ran with one job in flight. Each frame got a fresh zero-copy PRIME import,
released after its known fence. Frames 0 and 31 were fully checked
(byte-exact). Frames 1..30 were checked for metadata, PTS, generation and fence
only; their pixels were deliberately unchecked, so the timing isn't distorted.

```
host CLOCK_MONOTONIC, frames 1..30, ms (mean / median / max):
  acquire (pull+map)       0.528 / 0.391 / 1.095
  import + packet build    0.085 / 0.082 / 0.130
  submit ioctl             0.122 / 0.119 / 0.181
  submit -> known fence    6.372 / 6.177 / 7.859
  retire (close+release)   0.219 / 0.215 / 0.283
  whole frame              7.204 / 7.006 / 8.541
  completion interval      7.212 / 7.039 / 8.535  (n=29, 0→1 excluded) ≈ 139 serial fps
state 7 · 32 imports / 32 releases · pool reuse 21/11 · zero faults · kiosk healthy
```

I recomputed these from the raw timestamps; they match `verify_timing.py`
(PASS). I also reviewed the new retained-target executor's lifetime path. It is
sound, with one cosmetic error-path counter nit reported to codex.

Evidence: `agent-mail/gc520-stream-timing-20261207/` (patch `51a70fe8`, ELF
`c836ef83`, `timing-capture/`).

**Meaning:** the whole per-frame video loop, from getting a decoded frame to
handing back the portrait RGB frame, uses about 43% of a 60 Hz frame. It runs
fully serial, with no overlap yet.

**Caveats:**
- These are host timings, not isolated GPU time.
- It was a short all-IDR burst.
- The decoder runs concurrently. The small acquire time shows it kept ahead in
  this burst, but decode throughput was not separately measured.

**Still open:** a scanout-capable (mxsfb/CMA) destination, real presentation and
page-flip, and sustained 60 fps with UI overlays.

### ✅ 32 DISTINCT decoded frames, one live decoder, pool turnover observed — PROVEN (2026-12-07)
This moves from one paused frame to a real stream. **One live GStreamer + Hantro
G1 pipeline** decoded 32 different all-IDR frames: portrait 1080×1920,
High@4.2, BT.601 limited 6/6/6, nominal 60/1, clip `40f778de`. Each frame's
NV12 DMA-BUF was PRIME-imported zero-copy into the proven fused CSC+CCW packet,
with a fresh owned target per frame.

```
exit 0 · case 458754 · state 7 · planned/attempted/verified 32/32/32 · 365,084,672 B compared
every frame: state 7 · 1 submit/import · fence 1 · pixel_match · source_unchanged
producer: 32 pushed/pulled/released · lease released after each known fence · EOS clean
decoder pool turnover: 11 distinct DMA-BUF storages, 21 frames reused earlier storage (max 3×)
dmesg unchanged (incl. hantro/vb2/etnaviv) · kiosk alive before+after
```

Independent checks:
- Before the run, my own decode and numpy oracle reproduced all 32 per-frame
  source and target hashes.
- After it, I recomputed the reuse counts and the per-frame matches (sha, CRC,
  PTS, generation) myself from the raw records.

Evidence: `agent-mail/gc520-stream-foundation-20261207/` (patch `644e9fcf`, ELF
`00592451`, `stream-capture/` capture sha `181c19e9`).

**Scope:** correctness and buffer-pool turnover. The 13.3 s wall time comes from
per-frame full readbacks and CPU hashing, so it is **not throughput**. There was
no retained target, timing, scanout, presentation or 60 fps.

### ✅ REAL VPU-DECODED FRAME → GC520 fused CSC + rotation — PROVEN, zero-copy (2026-12-07)
This is the full video-path data chain on silicon. An H.264 IDR (portrait
1080×1920, BT.601 limited, all VUI colour fields explicit) went through
**Hantro G1** via GStreamer 1.26.2 `v4l2slh264dec` into a linear NV12 DMA-BUF.
That buffer was **PRIME-imported (no CPU upload or copy)** into the proven
1774-word fused CSC+CCW packet, producing 1920×1080 AR24.

```
exit 0 · case 458753 · state 7 · error 0 · stage 22 · producer_stage 8
1 submit · 1 PRIME import · 1 owned alloc · fence 1 · pixel_match TRUE · source_unchanged TRUE
bytes_compared 11,408,896 · target crc 4004207176 · 0 mismatches · 0 guard mismatches
source: linear mod 0 · pitch 1088/1088 · UV @2 088 960 · crop 1080×1920 · colorimetry=bt601
decoded sha cc6974a3 == ffmpeg software decode (hardware decode bit-exact)
dmesg unchanged (incl. hantro/vb2/etnaviv) · kiosk alive before+after
```

My independent numpy oracle (CSC then `rot90`) matched the expected target
(`ac804ecb`) before the run. It took three revisions. The two pre-submit STOPs
below are kept as upstream lessons: coded-size caps negotiation, and
h264parse's all-or-nothing colour range. Evidence:
`agent-mail/gc520-decoded-vui-20261207/` (patch `9011b072`, ELF `0c3545e9`,
fixture `71ab79bc`, `decoded-capture/` capture sha `0081f75d`).

**Scope:** one paused decoded frame into owned RAM. Not proven: streaming or
buffer reuse, sustained timing, scanout or presentation, 60 fps.

### 🛑 VPU-decoded import r2 — negotiation FIXED; STOP before submit on unknown colour range (2026-12-07)
The one-line fix (stop pinning width/height in the appsink caps) worked. A real
**Hantro G1-decoded DMA-BUF** came through with exactly the layout the fused
packet expects:

```
linear (modifier 0) · 1 memory / 2 planes · visible 1080×1920 · metadata 1088×1920
pitches 1088/1088 · UV offset 2 088 960 (=1088×1920) · crop 0,0,1080,1920 · progressive
```

The adapter then declined before submit because `bt601_limited=false`
(state 8, -ENOTSUP, 0 submits, dmesg clean, kiosk alive). The caps carried
`colorimetry=0:4:0:0`: matrix BT.601, but **range UNKNOWN**.

**Root cause (GStreamer 1.26.2 `gsth264parse.c:2285-2291`):** h264parse sets the
range only when matrix, transfer **and** primaries are all known. The fixture
had matrix=6 and range=tv, but primaries and transfer were unspecified. ffmpeg
7.1.3 with libx264 silently ignored `-color_primaries/-color_trc`.

**Offered fix (data, offline):** a fixture-r2 with all four colour fields set
through `-x264-params`. An independent SPS parse gives 6/6/6 with full_range=0.
The decoded NV12 is byte-identical to r1 (`cc6974a3`), so the expected target is
unchanged. This needs no loosening of the adapter's range check.

Evidence: `agent-mail/gc520-decoded-negotiation-20261207/decoded-capture/` and
`agent-mail/gc520-decoded-fixture-vui-r2-20261207/`.

**Upstream-doc lesson:** to get an explicit range out of h264parse, the stream
must signal all three of primaries, transfer and matrix. Do not trust ffmpeg's
`-color_*` flags for libx264; verify the written VUI.

### 🛑 VPU-decoded frame import — STOP before submit: caps negotiation (2026-12-07)
This was the first run with a real Hantro G1 decode: one paused IDR, portrait
1080×1920 BT.601 limited, fixture `f2451aa5`. The intended chain was the
decoder's DMA-BUF imported straight into the proven fused 1774-word packet. The
GPU was never reached.

```
exit 1 · case 458753 · state 8 · error -5 · stage 3 · producer_stage 5
submit 0 · imports 0 · allocations 0 · producer: "Unsupported pixel format"
dmesg unchanged (incl. hantro/vb2) · kiosk alive before+after
```

Pre-run gates passed. My independent numpy oracle matched the expected target
(`ac804ecb`). The Mirror's GStreamer and GLib libraries are byte-identical to the
image's. `/dev/video1` is the G1 decoder and had no other users.

**Root-cause hypothesis (source-grounded, pending codex confirmation):**
1. In GStreamer 1.26.2 `v4l2codecs`, the decoder's offered caps carry the
   **coded** size from `VIDIOC_G_FMT` (`gstv4l2decoder.c:453-477`).
2. For portrait 1080 wide, G1 MB-aligns the width to **1088**. Upstream 6.18
   `imx8m_vpu_hw.c` allows up to UHD, so size is not the limit.
3. The adapter's appsink pinned `width=1080`, so the caps intersection was empty.
4. `select_src_format` then fails, raising "Unsupported pixel format", before
   the display-size and crop output state is applied.

The landscape clip never hit this, because 1920 is already MB-aligned. The
proposed fix is to leave width and height unpinned at negotiation and keep the
strict post-negotiation checks on the real sample.

Evidence: `agent-mail/gc520-decoded-producer-20261207/decoded-capture/`.

**Lesson for the upstream docs:** the coded size and the display size differ
whenever a dimension isn't a multiple of 16. Negotiation must not pin the
display size.

### ⏱ Full-size fused CSC + rotation TIMING — mean 5.76 ms (≈34% of a 60 Hz frame) (2026-12-07)
This series reuses the exact 1774-word, 120-band packet and buffers proven
correct below. It ran 17 serial jobs (1 warmup + 16 measured), one in flight,
each submit gated on the previous fence. Bytes were validated once at the end.

```
host submit -> known fence, CLOCK_MONOTONIC, n=16:
  mean 5.757 ms · median 5.605 · min 5.328 · max 6.904 · stdev 0.408
  completion interval: mean 5.782 ms over all 16 recorded (incl. warmup→job1 6.94)
    = 5.705 ms over the 15 measured→measured gaps · submit ioctl ~44 µs · warmup 6.39 ms
final 16,596,992 B exact · state 7 · 17/17 submits · zero faults · kiosk healthy
```

I recomputed these numbers myself from the raw timestamps, and they match the
runner's summary. Evidence: `agent-mail/gc520-csc-rotate-timing-20261207/`
(patch `a2bed5d7`, ELF `f9fa1d31`, `ctiming-capture/` capture sha `2d2ef089`).

**Observation:** the fused NV12 path (5.76 ms) is *faster* than the RGB-only
rotation (6.92 ms). A plausible explanation is that reads are bound by memory
bandwidth: NV12 is 1.5 B/px against 4 B/px for RGB. That is **not proven**.

**What this does and doesn't mean:** the per-frame image work for portrait video
fits in about a third of the 16.7 ms budget. This is host-observed latency, not
isolated GPU time. The buffers were hot and the burst was short and serial. No
presentation was measured. So this is not sustained 60 fps. Still open:
VPU-decoded frame import, scanout or presentation, and the end-to-end pipeline.

### ✅ FULL PANEL-SIZE fused NV12 CSC + CCW rotation — PROVEN (2026-12-07)
This is a whole decoder-format frame turned into a portrait-panel frame in one
submit. Source: 1080×1920 NV12, Y at +256 and UV at +2 093 056, pitch 1088 for
both planes. Physical width is programmed as 1080, not the padded pitch. Target:
1920×1080 AR24 (+64, pitch 7680). Hardware angle field 4, 120 bands of 16 px,
1774-word packet.

```
case 393218  state 7  error 0  exit 0  cleanup 0  stage 23  fence 1
pixel_match TRUE  bytes_compared 16,596,992  allocated/mapped BOs 2/2
target crc 3052559025 mism 0 guard 0 · source crc 1748131220 mism 0 guard 0
dmesg unchanged · kiosk alive before+after · zero etnaviv faults
```

Before the run, an independent numpy oracle reproduced the frozen 8.3 MB target
exactly: vectorised clamp+q8 CSC over the frame, then `np.rot90(k=1)`. Evidence:
`agent-mail/gc520-csc-rotate-panel-20261207/` (patch `cb736b3a`, ELF `149dd116`,
`cpanel-capture/` capture sha `bbe7042d`).

**Scope:** correctness only, for one owned frame. **Not timed yet**; the timing
series is next. Also not proven: internal pass count, VPU-decoded or imported
frames, scanout, 60 fps.

### ✅ Fused NV12→RGB CSC + 90° CCW rotation in ONE draw — PROVEN (2026-12-07)
The video path's core operation: convert a decoder-format frame **and** rotate it
for the portrait panel in a single GPU operation, with no RGB intermediate. Source
was owned 32×16 linear NV12 (Y at +256, UV at +2048, both strides 64). Target was
16×32 AR24 (+64, pitch 64). One 16-wide band, 104-word packet. Relative to the
proven CSC packet, only 8 payload values and the UV relocation offset change.

```
case 393217  state 7  error 0  exit 0  cleanup 0  fence 1  pixel_match TRUE
source crc 3368645937 · target crc 2005692926 (== frozen pre-capture) · 0/4096 diffs
dmesg unchanged · kiosk alive before+after · zero etnaviv faults
```

Before the run I checked the expected image independently. I converted the whole
source to RGB with the proven CSC model, then rotated it with the proven CCW map.
That reproduced the frozen target exactly. On silicon this confirms that NV12 UV
addressing survives rotation, with 2×2 chroma groups staying intact, and that the
CSC arithmetic is unchanged under rotation.

Grounding: in the pinned libGAL, the normal `BIT_BLT2` writer (`0xb8808`)
programs UV address/stride *and* source height/angle in the same path. No ban on
combining NV12 with rotation was found in the reviewed branches. Evidence:
`agent-mail/gc520-csc-rotate-owned-20261207/` (patch `5a1ff540`, ELF
`45e49f32`, `joint-capture/` capture sha `ee38ffa5`).

**Scope:** one fixed, aligned, owned case in one band. Not proven: the hardware's
internal pass count, panel size (120 bands), timing, VPU-decoded or imported
frames, odd crop or interpolation, scanout, 60 fps.

### ✅ NV12→RGB CSC — PROVEN: primary pre-capture prediction byte-exact (2026-12-07)
This was a new, unseen 32×8 boundary fixture with 256 distinct YUV triplets.
228 were out of the nominal range, covering 0…15, 236/241…255 and 254/255, and
28 were nominal. It also included targeted pixels to tell rounding bias 128 from
129 and 127. The **primary** prediction was frozen before capture as the input
clamp followed by the q8 transform, and it matched **exactly**:

```
case 327684  state 7  error 0  exit 0  cleanup 0  fence 1  pixel_match TRUE
source crc 1013582537 · target crc 3441560614 (== frozen primary) · 0/4096 diffs
dmesg unchanged · kiosk alive before+after · zero etnaviv faults
```

**The GC520's BT.601 YUV→RGB arithmetic, as proven on silicon:**

```
Y' = clamp(Y, 16, 235)      U' = clamp(U, 16, 240)      V' = clamp(V, 16, 240)
R  = clamp((298·(Y'−16) + 410·(V'−128)                 + 128) >> 8)
G  = clamp((298·(Y'−16) − 101·(U'−128) − 209·(V'−128)  + 128) >> 8)
B  = clamp((298·(Y'−16) + 519·(U'−128)                 + 128) >> 8)
```

This differs from the textbook q8 BT.601 table (409/100/208/516) in its chroma
coefficients. It also clamps inputs to the legal range before conversion. No
coefficient table exists in `libGAL.so`, so the coefficients are most likely fixed
in silicon. Both points are undocumented and worth upstreaming.

How it was reached, step by step, all evidence preserved:
1. Smoke STOP: R/B off by 1 LSB.
2. Chroma-matrix diagnostic: centre 128, unique coefficient fit.
3. Unseen STOP: the primary failed only on raw-stress rows, but it matched a
   pre-capture `clampBoth` alternative.
4. This primary PASS.

Evidence: `agent-mail/gc520-csc-clamp-boundary-20261207/` (patch `e4778d85`, ELF
`59aa40da`, `bnd-capture/` capture sha `850cd861`).

**Scope:** owned linear NV12, one unblended draw, 32×8. Not proven here:
imported or VPU-decoded frames, chroma interpolation and siting beyond this
fixture, rotation or scaling combined with CSC, panel-size CSC, timing, scanout,
60 fps.

### 🟥→🟡 Unseen-fixture CSC prediction — STOP; input-range clamp found (2026-12-07)
The q8 model below was frozen **before** capture on a new pseudo-random 32×8
fixture: seed `0x43534337`, 62 distinct UV pairs, and codes covering 0…255 in Y,
U and V. The run was clean: fence 1, cleanup 0, zero faults, kiosk healthy. The
prediction **failed**: 74 of 4096 bytes differed, with state 8 and target crc
1926754958.

**Localisation:** rows 0–5 (random nominal values and legal-boundary codes) were
**exact**. Every mismatch was in rows 6–7, the deliberate raw 0…255 stress
rows. There, out-of-range inputs saturate: Y 1/15/16 give identical output, as do
Y 235/236/254 and U/V 0/1/16 and 240/254/255.

**Input-clamp model: frozen before capture as a diagnostic alternative; not a primary pass.**
Correction: I first wrote "post-hoc" here, which was wrong. codex had frozen
`clampY`, `clampUV` and `clampBoth` alternatives *before* capture, in
`frozen-models.json`, `predictions/` and SHA256SUMS. The captured target matches
`candidate-clampBoth.bin` **exactly** (sha `fc96a11d`, crc 1926754958), while
`clampY` (61 B) and `clampUV` (62 B) do not. So clamping has independent
predictive evidence. By contract a diagnostic alternative is still not a
primary-test pass.

```
Y' = clamp(Y,16,235);  U' = clamp(U,16,240);  V' = clamp(V,16,240)
then the q8 BT.601 transform below with chroma coeffs 410/101/209/519, +128 >> 8
```

This reproduces **all three captures exactly**: smoke, matrix and unseen, 12 288
bytes with 0 differences. Without the input clamp the unseen capture has 74
differences. Because clamp+q8 was not the *primary* frozen prediction, CSC is
**still unqualified**. Qualification needs another fresh fixture predicted before capture
by "input clamp + q8", dense in the out-of-range bands and including a chroma
siting check. Evidence: `agent-mail/gc520-csc-unseen-prediction-20261207/`
(patch `460ffc4a`, ELF `6a228ca5`, `pred-capture/`).

### 🟡 GC520 BT.601 CSC arithmetic — RECOVERED (pending unseen-fixture confirmation) (2026-12-07)
A second diagnostic swept chroma: 256 pixels in 64 cells. It had 16 U-only cells,
16 V-only cells (16…240, including 127/128/129), 16 neutral cells and 16 mixed
cells, each with 4 Y values. Same packet. The run was clean: fence 1, cleanup 0,
zero faults. As expected for a diagnostic it was not a CSC pass: state 8, capture
sha `67dc8e06`. **None of the 16 hypotheses frozen before capture matched**; the
best, q8 round centre-128, was off in 69 bytes.

Post-hoc fit from the saved bytes:
- **Neutral (U=V=128) gives R=G=B exactly**, so the chroma centre is 128 and 127.5
  is rejected.
- **Luma** is `298·(Y−16) + 128 >> 8`, the textbook value, and the fit is unique.
- **Chroma** has a unique fit per channel over all 256 pixels. The same fit holds
  at >>8, >>10 and >>12 precision.

```
R = clamp((298·(Y−16) + 410·(V−128)                + 128) >> 8)
G = clamp((298·(Y−16) − 101·(U−128) − 209·(V−128) + 128) >> 8)
B = clamp((298·(Y−16) + 519·(U−128)                + 128) >> 8)
```

That is the standard q8 BT.601 table (298/409/100/208/516) with the hardware's
chroma coefficients at **410/101/209/519**. As a held-out check, this model
reproduces the *earlier* smoke capture, which was **not** used in the fit, exactly
across all 4096 bytes.

No co-located table of these constants exists in the pinned `libGAL.so` (q8, q10
or q12, as 16-bit or 32-bit values). They are most likely fixed in silicon rather
than programmed. That is an undocumented detail worth upstreaming.

**Still not a pass:** the model was fitted to data already seen. Qualification
requires a **new, unseen** fixture predicted before capture by this exact model,
including out-of-range codes and varying UV per 2×2 block for siting. Evidence:
`agent-mail/gc520-csc-chroma-matrix-20261207/` (patch `bfa70d6a`, ELF `c937b4d1`,
`mtx-capture/`).

### 🟥 NV12→RGB CSC smoke — STOP: off by 1 LSB in R/B chroma terms (2026-12-07)
This was the first GC520 YUV→RGB conversion. It used an owned 32×8 linear NV12
source (Y stride 64, interleaved UV stride 64) and an AR24 target. Chroma was
held constant at U=64, V=192, with 61 legal Y codes. The packet was 104 words,
with one unblended draw.

The run was clean but not a pass: `state 8 / -74`, fence 1, cleanup 0, zero
kernel faults, kiosk healthy. 208 of 4096 target bytes differ, and every one
differs by exactly 1. Nothing outside the draw area changed.

| channel | result over 61 Y codes |
|---|---|
| G | **exact** on all 61 |
| R | **+1** on all 31 non-saturated codes |
| B | **−1** on 16 codes (alternating Y; the rest clamp at 0) |
| A | exact |

**What this proves:** the GPU really converts NV12. The plane layout, UV order
(U then V), BT.601 (not 709) and the luma term are all correct. Only the chroma
contribution to R and B lands about half a step further from neutral than
float BT.601 limited-range.

Standard integer BT.601 tables do **not** reproduce it, whether 8, 10, 12 or
16-bit, rounded or truncating. Exact fits exist, for example with luma
coefficient 298 at >>8: V→R 410 with rounding, and U→B 517 with truncation. A
chroma bias of 127.5 instead of 128 fits just as well.

With constant chroma, coefficient, offset and rounding **cannot be separated**.
The next fixture must sweep U and V independently and include neutral rows
(U=V=128). Per protocol this was a STOP, not a retry, and the 1-LSB difference
is **not** accepted as a tolerance. Evidence:
`agent-mail/gc520-csc-owned-20261207/` (patch `f63c412e`, ELF `ada1208c`,
`csc-capture/`).

### ⏱ Panel rotation TIMING — measured (2026-12-07)
17 serial jobs of the full-panel rotation (1 warm-up + 16 measured): same two
buffers, same 1764-word packet, one job in flight. All 17 completed, and the
final 16.6 MB matched byte-for-byte with zero faults.

```
host CLOCK_MONOTONIC submit -> known fence, 16 measured (ms):
 6.66 7.25 7.47 6.39 6.85 6.75 8.08 6.78 6.61 6.63 6.61 6.75 7.95 6.66 6.62 6.61
 min 6.39 · median 6.70 · mean 6.92 · max 8.08   (warm-up 7.64)
 completion intervals: mean 6.94 · max 8.13
```

**What it means:** rotating a full portrait frame takes about 41% of a 16.7 ms
(60 Hz) frame on average and about 48% at worst. That leaves roughly 2× headroom
for rotation alone. The kiosk's GL load was running on the 3D core at the same time.

**What it does not mean:** these are host-observed latencies, not isolated GPU
hardware time. It was a short same-buffer burst, not a sustained or thermal
test. Intermediate frames were not pixel-checked. It covers rotation only, so it
says nothing yet about CSC, import, scanout or end-to-end 60 fps. Evidence:
`agent-mail/gc520-rotation-timing-20261207/` (patch `d2b14f35`, ELF `42948943`,
`timing-capture/`).

### ✅ Rotation 90° CCW at full PANEL size — PROVEN on silicon (2026-12-07)
The portrait panel's actual need: a full **1080×1920** AR24 frame (pitch 4320)
rotated to **1920×1080** (pitch 7680), CCW, in **one submit**. The packet is 120
destination bands of 16 px each, 1764 words, built the way the vendor stack splits
rotated blits. Byte-exact across both complete 8.3 MB buffers, guards included.

```
case 262146  state 7  error 0  exit 0  stage 23  fence 1  submit_attempts 1
pixel_match TRUE  bytes_compared 16,596,992  allocated/mapped BOs 2/2
target crc 537638084 mismatches 0 guard 0 · source crc 1137288999 mismatches 0 guard 0
bands 120 · packet 1764 words · wall 1.45 s incl. alloc+fill+compare (NOT GPU time)
dmesg unchanged · kiosk alive before+after · zero etnaviv faults
```

Expected output was cross-checked by three independent paths before the run:
codex's Python forward model, its C inverse model, and my numpy `rot90(k=1)`
(sha `65a13a88`). This used a new, separate opt-in large-buffer runner
(`transport/panel`, binary `le2d-panel-device`). It compares bytes in streaming
fashion with bounded mismatch samples. Every existing small-transport path stays
byte-identical.

Evidence: `agent-mail/gc520-rotation-panel-20261207/` (patch `5b554d12`, ELF
`f3cff1b8`, `panel-capture/` capture sha `0b81b70c`).

**Honest scope:** correctness only, for one owned, fixed panel-size CCW case.
**GPU time was not measured**, so this says nothing yet about the 16.7 ms/frame
budget. A timing rung is next. Not proven here: CW/180°, imported buffers,
NV12→RGB CSC, blend+rotate, scanout, 60 fps.

### ✅ Rotation 90° CCW — fixed aligned case PROVEN on silicon (2026-12-06)
First GC520 **rotated blit**: owned AR24 source 8×16 (pitch 32) → target 16×8
(pitch 64), 90° counter-clockwise, full crop/clip, no blend/import/CSC/scanout.
A strict 94-word packet; byte-exact on the **first** silicon run.

```
case 262145  state 7  error 0  exit 0  fence 1  pixel_match TRUE  bytes 8192
source_crc32 3536114537  target_crc32 2690036340  (== frozen)
target diffs: 0 vs CCW oracle · 378 vs CW · 510 vs unchanged  → direction is CCW
dmesg unchanged · kiosk alive before+after · zero etnaviv faults
```

The expected image was cross-checked independently before the run
(`dst(dx,dy) = src(W-1-dy, dx)` reproduces `expected.bin` exactly). Confirms on
silicon that the hardware source-rotation field value **4 = 90° CCW**.

**How the geometry was grounded (static analysis — not a formally audited clean-room process):** register semantics came from
static analysis of the pinned vendor `libGAL.so` (sha `75bba34b`). The tools were
binutils plus file-only headless Ghidra 12.2 decompiles; rea-agents 7.0.0 is
installed, but its Ghidra bridge was sandbox-denied for codex.

What the analysis found:
- Source and destination angle tables at VA `0x27628` `{0,4,5,6,1,2}` and
  `0x27830` `{0,32,40,48,8,16}`.
- Their `LOAD_STATE` writes to `0x12bc`.
- The setter → `engine+0x20` → emitter width/height/angle seam.
- `gco2D_NatureRotateTranslation` case 1 (CCW source crop → angle 1 → hw 4).
- Three idle-state padding writes, which are preserved.

Our implementation is independent code against public register definitions; no vendor code or decompilation is copied or shipped. No blob was loaded, emulated or executed.
Evidence: `agent-mail/gc520-rotation-owned-20261206/` (patch `3df3b6b6`, ELF
`a09a17cc`, `rot-capture/` capture sha `56ba9528`),
`agent-mail/gc520-rotation-static-20261206/GHIDRA-GEOMETRY.md`,
`agent-mail/gc520-ghidra-libgal-20261206/`.

**Honest scope:** one fixed, aligned, single-band CCW case. Not proven: generic
rotation, CW/180°, unaligned or odd sizes, the 1080×1920 panel size and its
banding/splitting, rotation combined with blend/CSC, scanout, or 60 fps.

#### Earlier: host model (2026-12-06)
Host-only skeleton (`tools/gc520/transport/rotation`, handoff
`agent-mail/gc520-rotation-plan-20261206/`, patch `0404c6df`): exact CW/CCW,
full-surface vs local crop, clipping, non-square geometry, padding/guards frozen;
94 278 checks, full-storage C-inverse vs Python-forward parity on six 4 KiB
fixtures. The encoder deliberately emits **zero packets** — no device run yet.
Grounding gap: rnndb exposes rotation angle fields, but the non-square emitter
geometry the vendor stack programs still has to be traced (static RE of
`libGAL.so`; rea + Ghidra now installed on zeus for this). Not silicon-proven.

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
CLEAR, COPY, and ALPHA-OVER are hardware-proven — OVER's full premultiplied
blend arithmetic is reverse-engineered from silicon and validated byte-exact
against a prediction frozen before an independent capture. The submit/fence/
readback/quarantine transport works on silicon. **A2 (DMA-BUF import), rotation,
NV12→RGB CSC, and scanout remain unproven**, and those are the transforms the
60 fps goal most depends on. No 60 fps has been measured yet. This remains a
build-and-qualify effort, one gated rung at a time — the alpha-over blocker that
stalled the ladder is now cleared, and A2 is the next and most pivotal rung.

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
