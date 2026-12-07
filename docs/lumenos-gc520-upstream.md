# GC520 upstream evidence and product integration plan

This is the offline parallel lane, initially at evidence revision `d13c8a8`,
with the A2b3 allocator and fixed owned-rotation results recorded below,
including the panel-size streaming comparison, separate host-latency burst,
bounded owned-NV12 CSC prediction, small/full-size joint CSC/CCW cases, and
the separate joint host-latency burst, paused decoded-frame import and
bounded 32-frame source-pool turnover and the two-target 33-frame visible
correctness run, followed by the separate 300-presentation cadence window.
It packages already-recorded results; it does not change the transport or
enable a renderer. The bounded video-only cadence result satisfies its saved
criterion with the camera reader stopped; it is not production, overlay or
soak qualification. The serial hardware ladder remains owned
by the transport team in [the bring-up log](lumenos-gc520-bringup-log.md).

## What can be proposed upstream now

The [portable evidence directory](../tools/gc520/upstream/README.md) contains an
independent CPU oracle, observed synthetic vectors, input identities and tests.
It can accompany an etnaviv register-documentation discussion or a future
Mesa/libdrm regression submission. No external message or submission is made
by this work. Maintainers still decide the appropriate repository/test harness;
this does not invent a ready-made Gallium 2D compositor interface.

The measured configuration is GC520 model `0x520`, revision `0x5341`, product
`0x5202`, customer `0`, eco `0`, with the captured 13 feature words. Source and
destination are linear premultiplied AR24, global opacity 255, source factor
ONE and destination INVERSED. Little-endian memory byte order is B,G,R,A.
Register state is ALPHA_CONTROL=1, ALPHA_MODES=0x31000000,
COLOR_MULTIPLY_MODES=0. Do not generalize to another core/revision, straight
alpha, global opacity, other formats, or other state without new evidence.

For 8-bit inputs define `E(x) = x + (x >> 7)` and `k = 256 - E(As)`:

```text
B,G,R: out[c] = min(255, S[c] + ((D[c] * k) >> 8))
alpha: q = E(As) + ((E(Ad) * k) >> 8)
       out[A] = min(255, q - (1 if q >= 128 else 0))
```

This differs from an ideal nearest-rounded divide-by-255 reference. Source
alpha sweep: 768 pixels, As=0..255 and Ad={86,254,255}; complementary sweep:
768 pixels, As={2,64,128} and Ad=0..255. Nine alpha pairs overlap; there are
1,527 distinct pairs and 759 new complementary pairs. Both measured buffers
match the rule exactly, including guards. The complementary prediction was
frozen before that capture; its target SHA256 is
`4ac393cb50eaac2d106cb68c821718513a833b81d4bd60b5814712683f4523d4`.

The original run records correctly retain `state=8,error=-74,pixel_match=false`
against the old nearest-rounding oracle. The saved-data model pass is a
different statement. It cannot silently change the original result to PASS.
Likewise a prediction outside these measured colors is not another silicon
observation: e.g. S=(2,1,0,2), D=(128,64,0,128) predicts (129,64,0,128), RGB>A.
No captured matrix pixel exercises that case. Do not clamp it away or call
it confirmed hardware behavior. The older 3,917-pair count elsewhere concerns
a different alpha candidate model, not this final expanded/compressed rule.

The [rnndb note](../tools/gc520/upstream/rnndb-notes.md) separates the static
vendor bit-21 observation from the arithmetic evidence. Its semantics remain
unknown; no production bit or packet is changed. The package uses independently
written equations and synthetic observations, with explicit source identities;
it does not distribute vendor implementation material or claim an audited
clean-room process.

## PRIME results and their precise boundary

| Recorded test | Established result | Scope still open |
| --- | --- | --- |
| A2a source, case 131074 | Context A initializes/exports, independently opened B imports the same DMA-BUF and COPY reads it; source/target each match 4 KiB expectations | Foreign exporter, differing scatter-gather/cache protocol, decoder output |
| A2a destination, case 131075 | B COPY writes A's imported target; after successful fence both B's target view and A's own CPU_PREP-read view match the same 4 KiB expectation | Scanout eligibility, display presentation, asynchronous external producer/consumer stress |

Both saved records have state 7, errors 0, fence status 1, exports/imports 1,
source CRC32 2044969099 and target CRC32 442182194. Destination owner readback
adds another matching 4 KiB view (three snapshots of two physical BOs, not
12 KiB of unique storage). They are same-device etnaviv cross-client cached
GEM sharing, **not** a foreign VPU import. CPU initialization followed by
successful fence/readback does not establish every in-flight producer dependency
or retirement interleaving. Metadata, buffer hashes and owner result are in
`evidence.json`; staged binary/profile/operator and kernel-health provenance
stay with the original actor evidence.

### A2b3: foreign Hantro allocator prefix COPY

The new case 196610 passed on the recorded measured profile: state 7, exit 0
(actor record), errors 0, fence status 1, exports/imports 1 and byte-exact source
and target snapshots (0/4096 differing bytes each). The source is a fresh
**foreign** Hantro V4L2 `vb2_dma_contig` CAPTURE allocation, exported through
EXPBUF and imported by etnaviv. This extends the earlier same-device cached-GEM
results; foreign-allocator sharing for this arena COPY is now established.

The allocation was unqueued and CPU-initialized in a fixed 4096 B **AR24 test
arena prefix**. The GC520 copied 12 pixels (48 GPU-read bytes); verification
captured 4096 B from each BO, including guards. One foreign CPU WRITE start/end
and READ start/end sync epoch each completed with error 0. No QBUF, STREAMON or
decode occurred. This does not establish NV12 plane/layout or decoded-frame
producer completion, general foreign exporters/modifiers, CSC, scanout or fps.

Input identities: patch
`237a60b8b22952bd43c2c86488d01d562c8d34d3d5ead1695904e21917c0e179`,
ELF `3b6c019f211a001ed205fa9e7a059a6a1684f5b9107a3bd96ad6d631d4da5da2`,
saved capture
`3dbdd97212b48499dc095d1804c0f3ff5f9b21b2240ecfc09c41dbb29523905b`.
Local artifact/capture bytes and the source contract were rechecked offline;
the actor's zero-kernel-fault and healthy-panel observations remain external
runtime evidence, not something a JSON replay independently proves. Original
evidence: `agent-mail/gc520-a2b-querybuf-length-20261206/a2b3-capture/`.

**Two useful client findings, not kernel limits:** the earlier 6144 B sizeimage
gate omitted H264 MV/sync storage. For the negotiated 64x64 NV12 allocation,
6144 B image data + 1056 B MV/sync storage = 7200 B. The second gate incorrectly
expected QUERYBUF to return page-rounded backing length 8192 B; it reports the
logical 7200 B plane length instead. vb2 passes PAGE_ALIGN(length) separately to
the allocator; the 8192 B backing inference assumes 4 KiB pages and is not a
full-backing measurement in this capture. Neither client abort reached export,
import or GPU submission; their state 8/error -95 records remain failed attempts.
The Hantro G1 path here is stateless; those aborts did not establish a stateful
decoder requirement or a general inability to allocate/export CAPTURE buffers.

`evidence.json` and `foreign-copy-capture.json` preserve the exact result and
narrow qualification. The earlier blocked snapshot in the receipts-plan doc
is historical; this rung supersedes only its foreign-allocator COPY status,
not its still-open decoded-frame/display/renderer requirements.

### Fixed aligned owned AR24 CCW rotation

Case 262145 passed on its first recorded silicon run: exit 0 (actor record),
state 7, errors 0, fence status 1, source/target matches and zero differing
target bytes against the frozen CCW prediction. This is **one fixed tuple**:
physical source 8x16/pitch32 -> destination 16x8/pitch64, AR24, owned cached GEM,
byte64 offsets, full origin-zero crop/clip, no blending. All 128 opaque pixels
are uniquely tagged; the image occupies 512 bytes in each 4096 B object.

Independent forward mapping `(x,y) -> (y,7-x)` reconstructs the complete CCW
target, including untouched guards. The clockwise alternative differs in
378 bytes, so the result establishes hardware source-angle field 4 as CCW for
this tuple with destination angle 0. It does not qualify other angle values,
CW/180, mirror modes, nonzero crops/clips, multi-band/wider operations,
unaligned surfaces, imported rotation or panel-size operation.

Capture SHA256:
`56ba95281c6ef5a6b9ef8e50d67b0d39e330e1c019baba62fe01561ee1911982`;
patch `3df3b6b6bcaef1d56731999abff9802117a9b11760dae4cd094f038d027f2988`;
ELF `a09a17cce4726f03a94100a9f0411cbf5678010ac929adc0bfb00b119aa56378`.
Source SHA256 is
`f02e827becbd3211c3f71728993c4296fd3b0cf8bed57839bcee7d3feaac120d`;
CCW target is
`07d3752d4feb6de66013e1424108bef42072a1eed4d476d9ef71b5f1ea717a72`.
Saved-byte replay and artifact hashing were offline only. Actor staging/exit,
zero-kernel-fault and healthy-kiosk evidence remain external to that replay.
Original evidence: `agent-mail/gc520-rotation-owned-20261206/rot-capture/`.

**Provenance:** file-only Ghidra 12.2/JDK25 and binutils static inspection of
pinned vendor libGAL SHA256 `75bba34bce586d64ab07e1784820ecc5fdaf34ba4c9d47120f096ae0edf096a9`
grounded register width/height/angle/stride semantics and the worker/band
geometry for this aligned case. Public register definitions and independently
written harness/oracle code were used; no vendor code, decompilation or blob
was compiled, linked or shipped. See
`agent-mail/gc520-rotation-static-20261206/GHIDRA-GEOMETRY.md`. This explicit
static-analysis provenance does not claim an audited organizational clean-room
separation. Static analysis by itself was a prediction; the recorded byte-exact
run supplies the direction evidence for this fixed geometry.

### Fixed owned panel-size CCW rotation: streaming comparison

Case 262146 extends correctness to one owned full-frame AR24 RAM tuple:
source 1080x1920/pitch4320 -> target 1920x1080/pitch7680, byte64 offsets,
full origin-zero crop/clip, no blend. The fixed command contains 120 destination
X bands of 16 pixels, 1764 words in **one submit**, source-angle field4 and
destination0. Both BOs are 8,298,496 B: 8,294,400 B of image plus a 64 B prefix
and 4032 B tail guard. They are owned cached allocations, not imported buffers.

The actor records exit 0, state 7, fence status 1, errors 0, pixel_match true,
zero kernel faults and a healthy kiosk. After known completion, the pinned
runner reports comparison of all **16,596,992 B** from both BOs inside balanced
CPU read epochs: zero mismatches, zero guard mismatches and no FINI errors.
This is a complete-byte comparison reported by the runner, not a CRC-only test.

**Evidence format matters:** this run retains scalar streaming-comparison
results, not raw 8 MB GPU-written snapshots. Offline replay checks the saved
result and independently regenerates expected buffers; it cannot independently
recompare actual GPU bytes after the fact. The source/target SHA256s below are
the frozen **expected** buffers, not retained hashes of actual readbacks.
The actor's independent NumPy oracle matched that target before the run; the
portable package additionally reconstructs it with CPU forward pixel placement.

| Identity | SHA256 |
| --- | --- |
| Saved streaming result | `0b81b70cff9558a9d72912e229908dcbd2372d1ea37c02f7e139e29d1f3fff3b` |
| Full source patch | `5b554d122f7da37d529d47f282899ea745472300c16073d24540db0f8259f2f3` |
| Separate panel runner ELF | `f3cff1b8d6cac54b930a96f176fe4df756c795178e19c2e73769e03ffa0f5ca7` |
| Expected source, CRC32 1137288999 | `12e2e414c66e6169e7d2fd9e141eb8ee33b7d106bd52080c6f16bfcac9cb9b55` |
| Expected target, CRC32 537638084 | `65a13a88f2302282f26bb5154003f82d6701c1e449ea108d191b1400bdd3a68c` |

Original evidence: `agent-mail/gc520-rotation-panel-20261207/` and
`panel-capture/capture-clean.json`. The standalone `le2d-panel-device` is a
different artifact from the earlier small `le2d-ram-device`. Local source,
ELF, capture and expected-buffer identities were checked as files only;
actor staging, process exit, kernel-health and display observations remain
external to saved-result verification. No vendor implementation is added.

No GPU timing was measured: one successful submit and a fence deadline do not
establish frame time, sustained throughput or 60 fps. CW/180, arbitrary/wider/
unaligned/cropped geometry, imported rotation, CSC, blend+rotate, KMS scanout
and compositor integration remain unqualified. This was full panel-size RAM
correctness, not a panel takeover or display presentation.

### Full-size rotation latency: bounded same-buffer serial burst

The separate timing runner (case 262147) completed 17 planned serial jobs:
one warmup and 16 measured repetitions of the fixed full-frame owned CCW packet,
queue depth one. The final complete 16,596,992 B streaming comparison reported
zero byte/guard/FINI errors; the actor records zero kernel faults and a healthy
kiosk. Intermediate-frame pixels were **not** checked. The two BOs were
allocated/initialized once and reused without CPU reinitialization between jobs.

CLOCK_MONOTONIC before-submit -> after-known-fence/status measures **host-observed
component wall latency**, including submit/wait/observation/scheduling costs.
It is not an isolated GPU hardware timer. Setup and final CPU comparison are
outside that interval. Completion-to-completion intervals additionally include
retirement/rebuild/host gaps and are retained separately in the saved samples.

| Statistic, measured jobs 1..16 | Host submit -> known fence |
| --- | ---: |
| Minimum | 6.39 ms |
| Median | 6.70 ms |
| Mean | 6.92 ms |
| Maximum | 8.08 ms |
| Warmup, excluded from statistics | 7.64 ms |

Table values are rounded to 0.01 ms. The saved runner's integer mean is
6,917,652 ns (floor of the sum 110,682,439 ns divided by 16); the metadata also
retains twice the median, 13,408,311 ns, without rounding. All timestamp
equations and summary values were recomputed from
the 17 samples. First start to last known completion spans 118.739326 ms;
this is a short burst, not a sustained/thermal experiment. Largest observed
completion interval is 8.126260 ms, distinct from submit latency.

**Fair frame-budget comparison:** rotation alone fits within a 16.7 ms frame
with roughly 2x headroom at the worst observed component latency in this burst
(16.666667 / 8.081761 ~= 2.06). This is neither a measured end-to-end 60 fps
result nor an additive budget guarantee for remaining pipeline stages. It
does not qualify imports, decoded NV12, CSC, blend+rotate, scanout/presentation,
different buffers/cache states, asynchronous pipelines or sustained throughput.

Saved result SHA256:
`092cf8ce726cd7ea8824c735574527b26336995cd8b7e3a68b6ae442319e31f1`;
patch `d2b14f35ba2486058c9087d212ad3fe719727f611be271e6eea99c6184adfaed`;
separate timing ELF
`42948943add747be96f3ce9cb22959697d2eab6058c03a3808a54117156fd0a9`.
Original evidence: `agent-mail/gc520-rotation-timing-20261207/timing-capture/`.
Final expected source/target buffers are the unchanged frozen panel-correctness
fixtures. Saved-data replay checks timestamps and the final runner-reported
streaming result; it does not recover actual readback snapshots or establish
actor staging, kernel-health or observed-display facts independently.

### Owned 32x8 NV12 -> AR24 CSC: clamped Q8 primary prediction

The new boundary case 327684 passed against its **PRIMARY prediction frozen
before capture**, on a new fixture containing 256 distinct YUV triplets,
228 outside nominal code ranges. Source and target full 4096 B snapshots match
the frozen bytes, including guards; state 7, errors 0, fence status 1 and
pixel_match true. Actor exit, zero-fault and healthy-kiosk observations remain
external runtime evidence. Geometry/state are fixed: owned linear NV12 32x8,
Y at byte 256 and UV at 1024 in the same 4 KiB BO, both strides 64; owned AR24
target at byte 64 / pitch 128; one 104-word draw, PE_CONTROL=0, SRC_CONFIG=0x11000000.

For the recorded 601 state, define `Y'=clamp(Y,16,235)`,
`U'=clamp(U,16,240)`, `V'=clamp(V,16,240)`, then `C=Y'-16`, `D=U'-128`,
`E=V'-128`. The measured integer model is:

```text
R = clamp8((298*C + 410*E + 128) >> 8)
G = clamp8((298*C - 101*D - 209*E + 128) >> 8)
B = clamp8((298*C + 519*D + 128) >> 8)
A = 255
```

The shift is arithmetic with output saturation to 0..255. This empirical
model differs from a generic ideal BT.601 reference; the standard/generic M0
reference and earlier runner comparisons stay unchanged. A coefficient table
was not found in the reported static libGAL inspection. Fixed-in-silicon
coefficients are a plausible interpretation, not established by that absence;
neither unique internal arithmetic nor other color modes are proved.

**Preserve the discovery history:**

| Recorded run | Original comparison result | What the saved data established |
| --- | --- | --- |
| Smoke, case 327681 | STOP, state 8 / error -74 | One-LSB chroma disagreement with the original reference; no tolerance applied |
| Chroma matrix, 327682 | Diagnostic state 8 / error -74 | Discriminated chroma arithmetic; not a primary PASS |
| Unseen raw-input primary, 327683 | STOP, state 8 / error -74 | All 197 nominal positions matched; 74 byte differences at 59 out-of-nominal positions; full target matched a clamp-both alternative already frozen before capture |
| New clamp boundary primary, 327684 | PASS, state 7 / error 0 | New primary prediction matches all source/target/guard bytes; explicit boundary values distinguish bias 128 from 127/129 |

The final clamped model replays all four captured targets exactly, but that
does not retroactively relabel the first three comparisons. The pre-capture
clamp-both alternative has SHA256
`fc96a11d0120b3364f01f8a7af8bdae29907f9a74f8234255aeb7fcd51542c2b`;
its predictive success preceded the new boundary PRIMARY pass. Historical
freezing/order/staging facts remain with the actor's original proposal and
runtime evidence; offline replay verifies byte identities.

New boundary capture SHA256:
`850cd861b28d0672d803a9f543c88777ca63dabc26fcf967333f33c47a1b27f9`;
patch `e4778d856817b5e641e444c749c4ce65fcf3b11d9d56d11d645d83705d9d799f`;
ELF `59aa40dac4e3b5464b221f7f7626575026cc4723caaf6677604ce404eca3f927`.
Frozen source SHA256:
`b29b503a46dc5e7fbc99d90503a31b5c1eb02c29a619f114afb7000c691a3a46`;
primary target:
`2594f441031fe6078d211e2883fe414dbca4250582bf35bd18fdb79b9e2bd915`.
Original sequence: `agent-mail/gc520-csc-{owned,chroma-matrix,unseen-prediction,clamp-boundary}-20261207/`.
The package retains exact saved JSON and independent CPU model/replay code;
no vendor implementation or hardware execution is added by this lane.

This establishes the recorded owned linear NV12 tuple and sampled arithmetic,
not exhaustive YUV coverage, chroma siting/interpolation generality, odd crops,
different layouts/modifiers, decoder completion/imports, rotation, scaling,
blend+CSC, panel-size CSC, scanout or performance/60 fps. The independent
rotation timing cannot be added to an unmeasured CSC duration to claim a
combined pipeline result.

### Small owned NV12 CSC plus CCW: one commanded draw

Case 393217 adds a new combined operation proof; it does not merely infer
composition from the separate CSC and RGB-rotation tests. The recorded
primary prediction passed byte-exactly for **owned NV12 32x16 -> AR24 16x32**:
source Y at 256, UV at 2048, both strides 64 in one 4 KiB BO; target at 64 / pitch 64
in another. The full origin-zero window/clip uses source-angle4/destination0,
one 16-wide band, one commanded draw and a 104-word packet. It uses the
separately measured clamped 601/Q8 state. No scaling or blending is commanded.

The actor records exit 0 / state 7 / errors 0 / fence 1, complete source/target matches,
zero kernel faults and a healthy kiosk. Full source/target snapshots total
8192 B; the target's active 512 pixels occupy [64,2112), with untouched guards.
Independent CPU reconstruction converts source samples with the measured
model, then places `(x,y) -> (y,31-x)`. It matches all target bytes. The
clockwise alternative differs in 1390 bytes; unrotated linear order differs
in 1402. Alternatives are diagnostics, not accepted substitutions or retries.

| Identity | SHA256 |
| --- | --- |
| Saved result | `ee38ffa5b1a31f60d50d4ee948094f0ca30d8403cf0c13ca8fcd10a57272f3dd` |
| Source patch | `5a1ff54011cbcfcc0c8c66d1545fabbf560d0a48dbe4b73e5bd349647fca53e9` |
| Joint runner ELF | `45e49f3213d49ac79d47b6314c4598a97a1311cb67a6536c85499e1332c2e52b` |
| Source snapshot | `ae8307ca19a3148e4632255d363b42ff9da49b67af9ecfc23d20401124201073` |
| Frozen primary and actual target | `4359a6845f4c03f6bd2e4c9b6532d9dc21ccb6cd75e44f23eeb336b0d35cfac8` |

Original evidence: `agent-mail/gc520-csc-rotate-owned-20261207/`, including
`joint-capture/pure-stdout.json` and `verify_joint.py`. Local patch/ELF, saved
bytes and frozen expectations were checked without executing target code;
staging, historical prediction order, process exit, kernel-health and observed
display provenance remain external actor evidence.

**One commanded draw is not a measured internal physical pass count.** Only
two user GPU BOs are exposed and no separate user RGB intermediate/conversion
job is commanded. That does not reveal the silicon's internal processing.
Likewise the two-step CPU oracle says nothing about internal GPU passes.
This new result qualifies one aligned owned tuple, not arbitrary geometry,
odd crop/chroma interpolation, other color modes, imported/decoded lifetime,
panel-size combined operation, timing, scanout or 60 fps. The earlier RGB-only
rotation latency cannot stand in for the combined operation's unknown latency.

### Full-size owned NV12 CSC plus CCW: correctness only

Case 393218 extends the combined operation to a fixed owned synthetic
**1080x1920 NV12 -> 1920x1080 AR24 CCW** frame in one submit. Source physical
WIDTH is programmed **1080**, distinct from both padded byte pitches of 1088.
Y begins at 256, UV at 2093056; target begins at 64 with pitch 7680. The fixed
601/clamp/Q8 packet contains 120 16-pixel bands, 120 commanded draws,
1774 words, source-angle4/destination0 and no stretch/blend/mirror. One submit
does not establish the GPU's physical internal pass count.

The actor records exit 0 / state 7 / errors 0 / fence 1, pixel_match true, zero kernel
faults and a healthy kiosk. The pinned runner reports complete byte comparison
of **16,596,992 B** across both 8,298,496 B BOs, with zero mismatches, guard
mismatches or FINI errors. This includes source row padding, plane gap and
unused tail, not just active NV12. Source active data is 3,110,400 B;
5,188,096 B are inactive/padding/guards. Target active AR24 is 8,294,400 B plus
4096 B guards. These allocation/comparison counts are **not GPU traffic**
measurements and do not establish bandwidth.

The independent NumPy CSC->CCW oracle matched the frozen expected target
before the actor's run. The portable package additionally regenerates the
expected source and forward CSC/CCW output with CPU code, preserving visible
width/pitch separation and all padding. **No raw actual BO snapshots were
retained**: offline replay validates the saved streaming result and expected
bytes, not a fresh comparison against captured GPU-written frame data.

| Identity | SHA256 |
| --- | --- |
| Saved streaming result | `bbe7042d063d733a97d31064e4bdb6d5b5e731030f50562e6dc87a9cc4ddf860` |
| Source patch | `cb736b3a7abfd4f916aeb4d0dc2eb011a263f6d5fae83cc0290a41490d63b029` |
| Full-size joint runner ELF | `149dd11661f8b761fd3fe28d8f3f9c6e154978439fafe966b411a4fea97449c3` |
| Expected source, CRC32 1748131220 | `c571f4394fd4911cda200b5e78cdbad6dde4d6e630c625f7c3ed80daeec67948` |
| Expected target, CRC32 3052559025 | `57e7555790eb009194a4ca71d46e92260ab540a670585562a5b4709b45ac3b94` |

Original evidence: `agent-mail/gc520-csc-rotate-panel-20261207/`, including
`cpanel-capture/pure-stdout.json` and `verify_panel.py`. The expected hashes
above are not retained SHA256s of actual GPU readback. Local artifacts were
checked as files only; staging, historical freezing, process exit, kernel
health and the observed kiosk remain external actor evidence.

This is one fixed owned frame/profile and correctness only: no timing,
sustained/thermal behavior, VPU/foreign imports, decoded completion/lifetime,
different layouts/color modes/geometry, scaling/blending, scanout or 60 fps.
The older RGB-only rotation burst cannot supply this combined operation's
unknown latency. Full-size RAM output is not display presentation, and this
does not activate an image renderer or change the GC600 default.

### Full-size joint CSC/CCW host latency: short hot-buffer burst

The separate timing case 393219 completed 17 planned serial jobs (one warmup,
16 measured) with queue depth one, reusing the same preinitialized source and
target. The exact 1774-word/120-band packet, width 1080 versus pitch 1088,
expected bytes and cache/fence envelope match the preceding correctness case.
The final complete 16,596,992 B comparison reports zero mismatch/guard/FINI
errors; the actor records exit 0, zero kernel faults and a healthy kiosk.
There are no intermediate-frame pixel checks or retained raw actual snapshots.

The metric is **host CLOCK_MONOTONIC submit -> known fence wall latency**,
not isolated GPU hardware time. It includes submit/wait/observation overhead;
initial allocation/fill and final CPU comparison are excluded. Completion
intervals include prior-fence retirement, packet rebuild and host gaps too.

| Statistic, 16 measured jobs (warmup excluded) | Host submit -> known fence |
| --- | ---: |
| Minimum | 5.328 ms |
| Median | 5.605 ms |
| Mean | 5.757 ms |
| Maximum | 6.904 ms |
| Sample standard deviation, denominator 15 | 0.408 ms |
| Warmup, excluded | 6.386 ms |

Values are rounded to 0.001 ms. Raw latency sum is 92,105,710 ns, integer
runner mean is 5,756,606 ns, and twice the median is 11,210,377 ns. Population
standard deviation (denominator 16) is separately about 0.395 ms. Measured
completion intervals sum to **92,511,827 ns**, giving mean **5.7819891875 ms**,
median 5.6332505 ms and maximum 6.937971 ms. These are different events from
the submit latencies; all equations were independently recomputed. The entire
first-start -> last-completion series spans 98.897811 ms: a short burst.

The actor's 5.705 ms figure uses the **15 measured->measured gaps**, excluding
warmup->first-measured: sum 85,573,856 ns /15 = 5.7049237333 ms. The 5.782 ms
figure averages **all 16 recorded gaps**, including that first interval.
Both are reproducible definitions from the same capture, not a data error.
The initial package's broader discrepancy wording is superseded by these
explicit interval sets; no raw result was changed.

The joint mean 5.757 ms is lower than the earlier RGB-only rotation mean
6.918 ms **in these separate saved bursts**. This is not a controlled A/B
comparison or an attribution of cause. Smaller active NV12 input could reduce
source fetch demand, but a bandwidth explanation remains a **hypothesis**:
neither actual memory traffic nor isolated GPU time was measured, and compared
allocation-byte counts are not bandwidth counters. Cache/state/scheduling and
other differences are not resolved by these two reports. Do not infer a
universal acceleration ratio or an internal physical pass count.

Capture SHA256:
`2d2ef089a53c4dce4fe10df7f3915cee0cc5dde68c2993a287fe12995c0287c0`;
patch `a2bed5d772df71f6d4310dd3be12542b15554d14696f9a0812b7e3f78dfb189c`;
separate timing ELF
`f9fa1d31a187e63683f03d8517276fccd5e23440808df2aba84da57ac83f7029`.
Original evidence: `agent-mail/gc520-csc-rotate-timing-20261207/ctiming-capture/`.
Local artifacts, unchanged expected-buffer identities and saved timing data
were checked without running the target binary. Actor staging, historical
context, exit/kernel-health and observed kiosk facts remain external evidence.

This advances component host-latency evidence for a short fixed-content,
hot-buffer serial burst only. It does not establish sustained/thermal behavior,
fresh producer/VPU imports, intermediate-frame correctness, scanout/vsync,
presentation, combined UI/video scheduling or end-to-end 60 fps. A fast
component observation is not a measured display frame rate or a default
renderer promotion.

### One paused Hantro-decoded IDR -> PRIME import -> CSC/CCW RAM

Case 458753 advances from synthetic owned inputs to **one completed G1 H.264
IDR** held paused through DMA-BUF import, CSC/CCW and readback. GStreamer 1.26.2
`v4l2slh264dec` produces linear NV12 with visible crop 1080x1920, metadata width
1088, both pitches 1088, Y offset 0 and UV offset 2088960. One memory object holds
two planes; logical memory is 3,655,712 B within a 3,657,728 B exported FD.
These are the observed descriptor facts, not reused owned-fixture offsets.

The pinned runner reports one PRIME import, one owned target allocation/map,
one submit of the 1774-word/120-band CSC/CCW packet and a 1920x1080 AR24 target.
Known fence status 1, state 7 / errors 0, source_unchanged/pixel_match true, normal
producer release and balanced read epochs are recorded. The actor reports
exit 0, zero kernel faults and a healthy kiosk. GPU input is the retained
decoded DMA-BUF with **no CPU source upload**. That does not mean no CPU reads:
diagnostic source readbacks before/after GPU use are intentional.

The hardware-decoded compact visible NV12 matches the software reference:
3,110,400 B, SHA256
`cc6974a34c026fc41b80333a47be8fe119ae24399482f447fff0ca426fec7d6b`.
Reported comparison coverage is **11,408,896 B** = that compact source plus
the 8,298,496 B owned target. It is not both full BOs or all imported padding,
and is not memory traffic. Source is read twice for validation; that does not
double the declared comparison extent. The target is compared in full,
including guards, to the frozen CPU CSC/CCW reference. No raw actual target
snapshot is retained; offline software decoding/reference reconstruction
does not independently establish the actor's GPU-byte comparison.

| Identity | SHA256 |
| --- | --- |
| Saved decoded result | `0081f75d11aa60d5d352dab12c4a947cc84d571da81d4c3396449d7f3a0ef610` |
| Full source patch | `9011b072563dcba1b921db11ca2eeac3ceeedb9c2acb823c5aa2c71249f4da9f` |
| Decoded runner ELF | `0c3545e9d592426f73ca1713e31ca1a6f555a74e2bfb681524c85ac3ba55e643` |
| Synthetic compressed IDR, 24,962 B | `71ab79bcf6335a5ad6c6a5b2cbc65825c79636419fc3bb30b20a3f260f586ab4` |
| Frozen expected target | `ac804ecbedea6df2c370a0d13be7823aaf4da809a303ddf95eb774a4874f28f2` |

Original evidence: `agent-mail/gc520-decoded-vui-20261207/`, including
`decoded-capture/pure-stdout.json` and `verify_decoded.py`. Host software-only
FFmpeg decoding reproduces the frozen NV12 bytes; the measured CSC model plus
CPU forward CCW reproduces the expected target. Host ffprobe checks explicit
SMPTE170M primaries/transfer/matrix and limited range in the supplied clip.
Its recorded authoring recipe was not rerun by this packaging lane. No device
or target binary was run here; actor staging, live decoder identity/context,
prediction history, exit/kernel-health and observed kiosk remain external.

**Two preserved pre-submit STOPs are upstream integration lessons:**

| Attempt | Recorded failure | Bounded correction |
| --- | --- | --- |
| Initial decoded producer | state 8 / -5, producer stage 5, Unsupported pixel format | Allow coded-size probing instead of pinning display dimensions in request caps |
| Negotiation revision | state 8 / -95, producer stage 6, caps colorimetry `0:4:0:0` | Supply complete VUI; unknown range remains refused |

Both stopped before target allocation, PRIME import or GC520 submission,
released their producer normally and retain their original failures. The
first is not a GPU/import failure. In this 1.26.2 path, coded capture dimensions
are probed before display dimensions are published; constraining downstream
request width 1080 excluded coded 1088. Removing request width/height permits
negotiation while actual sample dimensions/crop/layout remain validated.
See the versioned [V4L2 decoder source](https://raw.githubusercontent.com/GStreamer/gstreamer/1.26.2/subprojects/gst-plugins-bad/sys/v4l2codecs/gstv4l2decoder.c)
and [H.264 negotiation source](https://raw.githubusercontent.com/GStreamer/gstreamer/1.26.2/subprojects/gst-plugins-bad/sys/v4l2codecs/gstv4l2codech264dec.c).

The [1.26.2 parser source](https://raw.githubusercontent.com/GStreamer/gstreamer/1.26.2/subprojects/gst-plugins-bad/gst/videoparsers/gsth264parse.c)
assigns range in the branch requiring known matrix, transfer and primaries.
The earlier clip's incomplete color description therefore lost its limited
range in this path. The observed FFmpeg 7.1.3/libx264 authoring invocation did
not emit all requested VUI from `-color_primaries/-color_trc` alone; explicit
`-x264-params colorprim=smpte170m:transfer=smpte170m:colormatrix=smpte170m:range=tv:chromaloc=0`
produced ISO primaries/transfer/matrix 6/6/6 and full_range 0. Verify emitted
SPS/VUI rather than assuming command-line intent. No caps override, range-guard
relaxation or general claim about every encoder/parser version is made.

This qualifies **one paused completed frame and retained producer lease**
through import into owned RAM. It does not qualify streaming decoder-pool
reuse, multiple in-flight frame generations/fences, different formats/crops/
color modes, performance/thermal behavior, scanout/presentation or 60 fps.
The older same-buffer burst cannot supply a decoded-stream throughput result.
The obsolete broad negative import flag is replaced by the precise paused-IDR
positive and a still-false generic streaming-import scope; historical records
and the GC600/default renderer remain unchanged.

### 32 distinct all-IDR frames: one live producer and source-pool turnover

Case 458754 extends the paused-frame result to **32 distinct decoded frames**
from one live GStreamer/Hantro G1 pipeline. Each linear NV12 DMA-BUF is
PRIME-imported into the 1774-word/120-band CSC/CCW packet, with a **fresh owned
target and DRM context per frame**, one job in flight. This establishes the
bounded source-pool case, not retained-target or import-cache operation.

All 32 recorded frames match the frozen source SHA/CRC, target CRC, index,
PTS and global generation, with state7/errors0/known fence1 and complete
reported per-frame pixel/guard comparisons. Coverage is **365,084,672 B** =
32 x (3,110,400 compact visible source + 8,298,496 owned target), not actual
GPU traffic. The actor records exit0, zero faults and a healthy kiosk. Target
SHA values in the corpus are pre-run expectations, not captured actual-target
SHA values; no raw GPU target snapshots were retained.

Storage turnover is recomputed from **(storage_device,storage_inode)** pairs:

| Observed property | Result |
| --- | ---: |
| Distinct exported storages | 11 |
| Frames using an already-seen storage identity | 21 |
| Maximum uses of one identity | 3 |
| Storage-use histogram | 10 objects x3 uses, 1 object x2 uses |

Numeric FD reuse is insufficient. These counts describe this captured producer
and workload, not a required generic pool capacity. Global frame generations
are 1..32 with PTS `i*1000000000//60`; local generation1 belongs to a **fresh
per-frame DRM-file namespace**, not a reused global generation. Source leases
are recorded held at each frame capture, all jobs reach known fences, and
the reviewed controller retires each lease after completion. Producer totals
are 32 pushed, 32 pulled, 32 samples/releases and 64 balanced READ epochs/
readbacks, with EOS/finished true and active false. Actual release ordering
and one-live-pipeline execution are supported by the reviewed runner and actor
context; JSON replay alone cannot authenticate that runtime history.

The input is a CPU-authored synthetic 32-IDR portrait clip, High@4.2, explicit
limited 601/VUI6/6/6, nominal60/1. All source hashes and target predictions are
distinct. That metadata defines the corpus, not an achieved wall-clock frame
rate. The started->finished interval is **13.304012720 s**, a readback-heavy
correctness/cleanup envelope, not component timing or throughput. Do not
derive a playback rate or bandwidth from that interval or compared-byte count.

| Identity | SHA256 |
| --- | --- |
| Saved 32-frame result | `181c19e99f3e3842d8dc7d997f05548114202452fdf0dc97333abd32e2c5033a` |
| Full source patch | `644e9fcf351ff70e6259620c63e6f422968a70f6efc11a17b294629e97b34d2d` |
| Stream runner ELF | `0059245188a40546b9ac29ed748bb2f1c0c54136b89a9de45c44982e9bf92374` |
| Encoded synthetic corpus, 779,404 B | `40f778deebd6eb3300a2c5aa3ac817f72ee518ee6fbc4d05cadd7f9f647cb9fd` |
| Frozen per-frame contract | `b82945f40353988c80c01694804507b8b3c36881ef633569ec7377e2c5e8d2d6` |
| Software-decoded 32-frame reference, 99,532,800 B | `ec012452c13fe9ec58f968ef5d976cd8137ef200298c89071f6de73fe4bd4ff9` |

Original evidence: `agent-mail/gc520-stream-foundation-20261207/`, including
`stream-capture/pure-stdout.json` and `verify_stream.py`. The package binds
the exact corpus contract and saved result, recomputes storage counts and
checks every per-frame report. Optional host FFmpeg software decoding verifies
all source hashes/CRCs; target predictions are the supplied frozen C/CPU-oracle
contract (independently reviewed by the actor), not a new 32-target oracle run
by this packaging lane. The raw 99 MB reference is not shipped. Actor staging,
hardware decoder, exit/kernel-health and observed kiosk facts remain external.

This qualifies one bounded all-IDR source-pool turnover/correctness experiment.
It does not qualify retained targets, persistent import caches, arbitrary
pool sizes/long-GOP/B-frame dependencies, multiple in-flight jobs, timing,
sustained/thermal behavior, scanout/presentation, overlays or end-to-end 60 fps.
The generic streaming and retained-target flags remain false; the new positive
names only this 32-distinct-frame all-IDR result. No renderer is activated.

### Retained target: fresh-frame host-latency burst, endpoint pixels only

Case 458755 uses **one retained owned target/mapping and one render context**
through 32 distinct all-IDR frames from one live G1 producer. Each source is
PRIME-imported afresh, one job at a time, and retired after its known fence.
This advances the retained-target host-latency experiment; it does not qualify
a generic streaming renderer or persistent import cache.

**Only frames 0 and 31 are pixel-checked**, both byte-exact against the frozen
corpus, including target guards and source-before/after checks. Frames 1..30
validate descriptors, PTS, global generation and known fences, with pixel
checks explicitly disabled. Their zero mismatch counters are not evidence of
zero pixel differences. The two endpoints report 22,817,792 compared bytes;
no raw actual target snapshots were saved. The previous all-32-pixel result
remains separate: it used fresh targets/contexts, not this retained target.

Host CLOCK_MONOTONIC intervals recomputed from the saved per-frame timestamps:

| Interval | n | Mean ms | Median ms | Max ms |
| --- | ---: | ---: | ---: | ---: |
| Acquire source | 30 | 0.528 | 0.391 | 1.095 |
| Acquired -> import/build ready | 30 | 0.085 | 0.082 | 0.130 |
| Submit ioctl | 30 | 0.122 | 0.119 | 0.181 |
| Submit -> known fence | 30 | 6.372 | 6.177 | 7.859 |
| Known fence -> source retired | 30 | 0.219 | 0.215 | 0.283 |
| Acquire start -> retired | 30 | 7.204 | 7.006 | 8.541 |
| Successive known completions | 29 | 7.212 | 7.039 | 8.535 |

Stage measurements cover frames 1..30. Completion gaps cover 1->2 through
29->30, excluding 0->1 because frame0 CPU diagnostics happen after its known
completion. Submit-ioctl time is contained in submit->known-fence time: these
columns are not additive. No measured whole-frame/completion interval exceeds
1/60 s; that budget observation is not proof of physical presentation at 60fps.
Acquisition includes delivery/wait from this live pipeline, not an isolated
decoder benchmark. Decode throughput was not separately measured.

The result reports one target allocation/mapping, 32 imports and 32 releases;
11 source `(storage_device,storage_inode)` identities with 21 reuse events
(maximum three uses), balanced four source READ epochs/readbacks, EOS/finished
and no producer error. The reviewed controller retains the target and releases
each source after known completion; actor evidence supplies execution identity,
exit0, zero kernel faults and healthy kiosk. Saved data alone cannot authenticate
runtime ordering. The descriptor-local generation1 is distinct from the stream generations
1..32; it is not itself evidence of cross-frame storage lifetime. No renderer or display is activated
by this evidence package.

| Identity | SHA256 |
| --- | --- |
| Saved retained-target result | `d7adac33bec050bc71e34ec77f3078708a69519cabb984762371428ef69538fc` |
| Full source patch | `51a70fe8261f00bf6e5bc50b317fe388e44b31682442a562772964e9b7a89018` |
| Timing runner ELF | `c836ef83abb178a8f726ea967a95bbfb24fdb380162211bf0307057900a6d221` |

The encoded corpus and contract are unchanged from the preceding 32-frame
experiment (40f778de / b82945f4). Original evidence is in
`agent-mail/gc520-stream-timing-20261207/`, including `verify_timing.py`.
The package independently recomputes every stage/gap statistic and storage
count. The 1.102297582 s start/end envelope includes setup, endpoint diagnostics
and cleanup and is not used as throughput. This is a short serial all-IDR burst,
not isolated GPU time, sustained/thermal performance, arbitrary decode streams,
scanout, presentation, overlays or end-to-end 60fps. The broad retained-target
streaming and generic renderer flags remain false; the narrow positive records
only this measured host-latency case. GC600/default readiness is unchanged.

### Private mxsfb foreign destination: owner-side RAM readback

Case 524289 writes the unchanged **1774-word/120-band NV12 CSC+CCW packet**
into a new private **mxsfb-drm dumb object**, exported by its owner through
PRIME and imported into etnaviv as the foreign destination. The source is the
previously qualified synthetic **owned** 1080x1920 NV12 pattern (c571f439),
not a decoded G1 source. There is one submit, one owner allocation/export,
one destination import and one owned source allocation; no owned RGB target
or CPU RGB upload/fallback is used.

| Extent | Recorded value |
| --- | ---: |
| Owner dumb geometry | 1920x1081, 32bpp |
| Pitch | 7680 B |
| Logical dumb size | 8,302,080 B |
| Exported/mapped extent | 8,302,592 B |
| Active AR24 image | 1920x1080, offset 64, 8,294,400 B |
| Guard bytes | 64 prefix + 8128 suffix = 8192 B |
| Owned source comparison | 8,298,496 B |
| Total reported comparison coverage | 16,601,088 B |

The logical dumb size and page-rounded exported extent are intentionally
separate. The extra row and offset 64 are part of this guarded RAM experiment;
no framebuffer format/offset acceptance follows from dumb allocation alone.
The recorded owner node was `/dev/dri/card1`; that is historical evidence,
not a runtime node-selection rule for an image or renderer.

After the known successful fence, the runner reads the complete target through
**the owner's MAP_DUMB mapping**, within balanced DMA_BUF_SYNC READ epochs and
full-system CPU ordering barriers. The foreign target is never mapped or
CPU_PREP'd through etnaviv. Target initialization similarly uses the owner's
WRITE epoch; only the owned source uses etnaviv cached CPU_PREP/FINI.
Successful SYNC by itself does not establish cache maintenance: the staged
exporter has no CPU begin/end callbacks. The owner-side full comparison is
the concrete evidence, not an assumption that generic SYNC flushes a WC map.

The saved report records target CRC **769486069**, source CRC 1748131220,
zero mismatches/guard changes, source unchanged and clean epochs/cleanup.
The actor reports exit0, zero kernel faults and a healthy kiosk. No raw actual
GPU target snapshots are retained; the exact-byte comparison is a pinned-runner
report. Host tests independently regenerate the expected source and CSC/CCW
image, extend its guard tail by 4096 bytes and verify expected full-buffer SHA/CRC.
These expected digests are not hashes of retained actual GPU snapshots.

| Identity | SHA256 |
| --- | --- |
| Saved foreign-destination result | `49cea95a93c8fa86ea6218dd13d22a397050d9bc251e344bb413516419b4fc39` |
| Full source patch | `64e6cac33743184f89c931b956bef1bafaf0528f4b03587feb6ba17b42e05e9c` |
| Runner ELF | `fc294660f05002b312904591547b7d9d5ccdb33c9b206bf31d88dad72a88aeff` |
| Expected owned source | `c571f4394fd4911cda200b5e78cdbad6dde4d6e630c625f7c3ed80daeec67948` |
| Expected foreign target, including guards | `eff49bf0d0cc7f08e54047729ca2349f15a7b9121c557c978f140dbe07f9298a` |

Evidence is in `agent-mail/gc520-mxsfb-destination-20261207/`, including
`verify_destination.py`. Staged source grounding describes the reviewed 6.18.60
helper, not exact provenance of the running legacy dirty kernel. DMA-address
contiguity does not prove physical CMA backing; this API/result is not used
to assert physical contiguity.

There were **no framebuffer, plane, CRTC or master-control operations**.
This qualifies only one RAM foreign-destination tuple. It does not recombine
the decoded-source path, register a framebuffer, establish scanout/presentation,
measure timing or prove 60fps. Future framebuffer acceptance, display-owner
coordination, consumer retirement/restoration and decoded streaming remain
separate rungs. GC600/default readiness and the image bake plan are unchanged.

### Paused G1 decoded source and mxsfb foreign destination together

Case 524290 recombines the real decoded-source and private foreign-destination
legs in **one submit of the unchanged 1774-word/120-band CSC+CCW packet**.
A paused Hantro G1 decoded NV12 DMA-BUF is imported as source; the mxsfb-drm
exported dumb object is imported as destination. There are **zero owned GPU
allocations and zero GPU/importer mappings**. This does not mean no CPU access:
the source is snapshotted for validation and the owner maps/initializes/reads
its display-driver object. No source or RGB CPU upload/converter fallback
feeds the GPU operation.

The existing fully tagged one-IDR clip is reused unchanged (71ab79bc), with
software-reference decoded SHA cc6974a3 and explicit BT.601 limited range.
Its coded/metadata width is 1088; visible crop is 1080x1920. Source pitches are
1088/1088, offsets 0/2088960, with one memory and two planes. The reported
3,110,400 compact active source bytes differ from the padded memory extent
3,655,712 and exported FD extent 3,657,728. These descriptor bounds are checked;
source and target storage_device/storage_inode pairs are distinct.

The target remains 1920x1081x32, pitch 7680, logical size 8,302,080 and exported
extent 8,302,592. The 1920x1080 image begins at offset 64 with 8192 guard bytes.
After the known successful fence, the owner's mapping is read inside its
balanced DMA_BUF_SYNC READ epoch, with the reviewed CPU ordering barriers.
No foreign importer CPU_PREP/mmap is used. The source is snapshotted before
and after and reported unchanged, then released during known-complete cleanup.
SYNC success alone is not cache-maintenance proof, and the API establishes
no physical CMA-contiguity or framebuffer acceptance claim.

The saved result reports **target CRC 1755748580, source CRC 2022052628, zero
pixel/guard mismatches**, state7/errors0/release0, two source READ epochs and
one owner WRITE/READ epoch. Reported coverage is **11,412,992 B** = 3,110,400
compact source + 8,302,592 full target, not the full padded source allocation
or GPU traffic; the second source read does not double that declared extent.
The actor independently checked the output with a NumPy oracle and reports
exit0, zero faults and healthy kiosk. Raw actual GPU snapshots are unavailable;
this package replays the saved report, not retained raw GPU target bytes.

| Identity | SHA256 |
| --- | --- |
| Saved combined result | `6747663f588424e564de63638df33dabf89d313f06344da07984a7130bb3e4c2` |
| Full source patch | `68542a6745595a64da599d4c5382523eb95454e1f2c540eeb4c82ac0b8212816` |
| Runner ELF | `23c343356cbe57b8b388fcaa7716b28c61988288f776486211c0766c10f0699c` |
| Unchanged encoded fixture | `71ab79bcf6335a5ad6c6a5b2cbc65825c79636419fc3bb30b20a3f260f586ab4` |
| Decoded reference | `cc6974a34c026fc41b80333a47be8fe119ae24399482f447fff0ca426fec7d6b` |

Original evidence: `agent-mail/gc520-native-decoded-20261207/`, including
`verify_native.py`. Host tests check capture/descriptor/epoch/import/cleanup
records and derive the expected extended-target CRC from the previously
frozen decoded-frame target plus 4096 A5 guard bytes. The existing optional
software fixture/oracle test independently checks that original source and
CSC/CCW target; the new CRC derivation is an expected-reference check, not
a newly retained actual-target SHA. Runtime ordering, actor NumPy comparison,
ELF staging and kernel/kiosk context remain externally supplied evidence.

There were **no framebuffer, plane, CRTC or master-control operations**.
This qualifies one paused-frame combined RAM tuple only. It does not establish
streaming reuse, timing, framebuffer acceptance, scanout, presentation, overlays
or 60fps. Generic streaming/display flags remain false, and GC600/default
readiness and the image bake plan are unchanged.

### One visible Wayland frame and real consumer retirement

Case 589825 presents one real G1-decoded frame after GC520 fused CSC+CCW into
the private mxsfb-native target, through **the existing kiosk Weston**. The
client commits an XR24 LINEAR 1920x1080 DMA-BUF, scale 1, buffer_transform 90
(enum 1), with configured portrait surface 1080x1920. There is one GPU submit
and one content-buffer commit. The actor reports the user watched a clean
full-screen colored gradient, then saw the normal kiosk return. **Corner
orientation was not noticed**, so exact upright/corner orientation is not
claimed as observer-qualified.

The saved successful trace reports **presented 1, discarded 0, kind 15**, refresh
16,666,666 ns. The presentation-time flags are VSYNC(1), HW_CLOCK(2),
HW_COMPLETION(4), ZERO_COPY(8). In pinned Weston 14.0.2
`libweston/backend-drm/state-propose.c:1076-1085`, ZERO_COPY is assigned to
non-cursor DRM-plane presentation, not renderer composition/cursor copying.
Thus this event supports one non-cursor-plane zero-copy presentation of this
client buffer. It does not identify the primary-vs-overlay plane, prove general
overlay composition, or imply no earlier GPU conversion or CPU diagnostics.
The precise source/protocol bytes are pinned in the evidence metadata.

One feedback event and its refresh period are not sustained 60fps cadence.
The immutable frame was held for **8.001574825 s** measured from local feedback
receipt to detach request; it was not a stream of newly decoded frames. The
saved report still records the prior source/target CRCs, exact 11,412,992-byte
RAM comparison, known successful fence and unchanged source. Raw actual GPU
snapshots remain unavailable; actor execution/observer context is external.

The corrected teardown keeps the wl_buffer proxy and **all backing/import/
export/GPU/producer references alive** while destroying only its own roles
and surface:

1. NULL detach/commit, then protocol sync acknowledgement.
2. Destroy own xdg roles and wl_surface; keep wl_buffer/backing alive.
3. Acknowledge role/surface-removal sync.
4. Receive the genuine wl_buffer.release on the still-live proxy.
5. Destroy wl_buffer, receive final sync, then perform private cleanup.

In the captured client CLOCK_MONOTONIC receive timeline, release arrives
**62.423157 ms after role-removal acknowledgement** (63.281750 ms after local
role-request queuing ended); final sync follows release by 0.596727 ms.
These are client callback/request times, **not pure page-flip latency or server
refcount traces**. They do not identify the last server busy reference. The
client did not observe another client's replacing presentation:
`replacement_presentation_observed=false` remains unchanged. The separate
operator report that the kiosk returned normal is not fabricated presentation
feedback from Cog. Raw `software_restored_pending_observer=true` is preserved;
the external report supports visible content/return, with corner orientation
still unconfirmed.

The earlier **r1 STOP remains failed**: state 9/error -110/cleanup -110, one kind 15
presentation and detach acknowledgement, but zero releases, no final sync,
no explicit private cleanup and no watched appearance/restoration. Waiting for
release before destroying roles/surface formed a source-grounded circular
lifetime prerequisite; the exact live GL/plane reference was not identified.
The reorder removes that wait-before-destroy dependency without relaxing
fences/timeouts or resetting Weston. r1 presentation feedback does not
retroactively make its retirement or overall result PASS.

| Identity | SHA256 |
| --- | --- |
| r1 STOP capture | `2d5847534c35146ee87d9499e5ac399afdbb24ff017c76c4d60a62329e9c6629` |
| Successful retirement trace | `a009fc10c05b7b1a517810cfa6f456096cf93f9475447d13f866ea2a99ad1e6c` |
| Successful full source patch | `faaea518cc9056542591ccd78b7cbbb90d799d6311d2cef7caec5fcf14b68c2c` |
| Successful client ELF | `5aa5729db75f3f2ce0af14ed4b22fdbe779001f6a1cdfd66d3504c70a5fd47ed` |

Evidence is under `agent-mail/gc520-native-visible-20261207/` and
`agent-mail/gc520-native-visible-retire-trace-20261207/`. Host checks replay
both exact saved outputs, recompute receive-time deltas and preserve r1 failure.
The successful checker requires supplied exit 0, but parent health, observer
report and hardware staging/fault context remain external. The actor reports
Weston/Cog unchanged, kiosk normal and zero new faults. Client flags record
no direct framebuffer or service/master control; Weston remains the display
owner. This is not a claim that the server used no KMS operations.

The new positive names **one presented and retired decoded frame**. Broad
renderer/scanout and 60fps qualification flags remain false; streaming, sustained
cadence, overlays, general compositor integration and exact observer-verified
corner orientation remain open. No code/profile/default/image change follows
from this evidence package; GC600/default readiness is unchanged.

### Historical 33-frame visible correctness run: two reusable native targets

Case 589826 extends the single-frame case to **33 presentations from one live
G1 decoder and two mxsfb-native targets in one render namespace**. The fixture
has 32 distinct synthetic images; index 32 repeats fixture image 0 with a new
generation and PTS. It is not 33 distinct content images. All 33 decoded NV12
sources were imported into the fixed fused CSC/CCW path and retired after known
fences. Target slot reuse waits for the previous real Wayland buffer release.

The saved successful software record reports state 7, errors 0, 33 submits,
33 commits/presentations, kind 15 on every frame and no discarded feedback.
The runner checked every frame against the frozen source/native-target CRC
contract **and every target image/guard byte**, with unchanged sources.
Those are runner-reported complete comparisons; raw actual GPU target snapshots
were not retained for independent offline re-comparison. Eleven decoder storage
identities recur across the 33 leases. Source imports/releases balance at 33;
the two slots have 17/16 commits and actual releases, one allocation/map/export
each. Role removal, release-driven retirement, final sync and private cleanup
completed; the producer reached EOS. The actor reports a watched successful
appearance and normal kiosk return (the user's report was "worked great").

Host CLOCK_MONOTONIC submit-to-known-fence across all 33 jobs is **6.702854 ms
mean, 9.019114 ms maximum**. This includes host submission/wait/observation;
it is not isolated GPU hardware time. Full CPU readback/CRC/source diagnostics
make 32 presentation intervals span 14.016527 s, about **2.283 presentations/s**.
Nominal 60/1 PTS and 16,666,666 ns refresh feedback do not turn this deliberately
slow correctness run into a cadence test. The later serial cadence result is
independent evidence, not a reinterpretation of these intervals.

**Software and observer success did not pass the frozen clean-kernel gate.**
The actor log records one `cma_alloc` failure, 893 pages / 3,657,728 B, error -16.
All 13 requested pool creations succeeded (two bitstream, eleven capture),
without observed renegotiation. Higher-level DMA fallback is consistent with
successful allocations, but these records do not identify a kernel caller
stack or prove that this warning belongs to one particular G1 buffer/fallback.
Thus this package preserves the external clean-kernel criterion as **STOP**;
"no new GPU fault" must not become "no kernel warning" or an overall PASS.

Linux memory samples report total CMA 131,072 KiB and a lowest sampled free
value of **9,664 KiB (~9.44 MiB)**. This is three sampled contexts, not a
continuous minimum, leak proof or complete allocation-lifetime trace. A third
target was not authorized under that observed 128 MiB workload; this does not
prove every possible three-target workload on 128 MiB is impossible. No CMA
size, pool size, graphics default or image behavior changes in this package.

The preceding run remains **STOP**: external watchdog expiry, child state 8 /
error -125, 19 completed exact ZERO_COPY frames, no producer EOS. Twenty source
leases were acquired/released during cleanup; the remaining frame records are
not successful submissions. The old scalar WC readback was too slow for its
watchdog. The corrected runner bulk-copies the same owner mapping into ordinary
heap RAM inside the existing DMA_BUF_SYNC READ epoch, then compares the cached
copy. It keeps the pixel/guard/source checks; no GPU packet or extra CMA buffer
was added. Successful private teardown cannot retroactively complete old frames.

| Identity | SHA256 |
| --- | --- |
| Preceding 19-frame STOP | `3e15cf94a5969297da2705a494e43b120e45de259a042d510764b5dd792e9446` |
| Successful software 33-frame result | `550a1b42610ede8a5c85977b0cf011d10dd2ef065d8c5d19e96d490abb16052e` |
| Full source patch | `21df29999e9175381a3bacb0625e57504e8f1823829594587ba996ba47e0b4bc` |
| Client ELF | `39e53eb82ed1ed982c9f46c575b2b8f1f0d60648cfe4037fbd8bd395b5c345a2` |
| Frozen 32-image source/native-target CRC contract | `b23ea2b32ca9a6e65fd61a64f3590542fd6a7645303fb01a09d95a22d93d35fe` |

Original evidence: `agent-mail/gc520-visible-stream-33-20261207/` and
`gc520-visible-stream-readback-20261207/`. The portable bundle retains exact
result and contract bytes; local patch/ELF hashes were rechecked as data only.
It introduces no device executable, hardware access, compositor/profile change,
overlay qualification or sustained/cadence claim from this run.

### Short visible cadence window: camera-active STOP and camera-stopped PASS

Case 589827 uses one live G1 decoder, the same fixed GC520 fused CSC/CCW packet,
two native mxsfb targets and the existing kiosk Weston. Both runs submitted and
presented **333 frames**, all with kind 15 / ZERO_COPY and no discarded feedback.
The source is the same 32-image synthetic all-IDR corpus repeated, not 333
distinct images. One GPU render namespace and release-driven two-slot reuse
remain; the client does not take DRM master or restart the compositor/browser.

The bounded measurement selects **frames 32 through 331 inclusive**: 300
presentation timestamps and exactly 299 intervening gaps. Frames 0..31 are
warmup; 332 is the final diagnostic. **Only 0 and 332 receive full source/target
pixel and guard checks. None of the 300 measured frames is pixel-checked.**
Their generation/PTS, known fence, layout/profile, lease and feedback metadata
are checked. Zero mismatch/CRC fields in an unchecked record are not pixel
evidence. The 33-frame correctness run above supplies separate all-frame checks;
it does not retroactively check these 300 measured images.

| Saved run | Consecutive measured vblanks | Rate from 299 timestamp gaps | Individual gap range | Saved cadence criterion |
| --- | ---: | ---: | ---: | --- |
| Debug camera reader active | 295/299; four sequence jumps of 2 | 59.208847 Hz | 16.286–33.327 ms | **STOP** |
| Same reader stopped | 299/299; every sequence delta 1 | 60.000377 Hz | 16.272–17.062 ms | **PASS** |

The criterion requires sequence delta 1 on every measured pair, each gap within
±10% of 1/60 s, and the mean within ±1%, alongside the fixed feedback/profile
checks. A zero process exit/state 7 is insufficient: the first run completed and
retired cleanly yet still failed cadence. No tolerance or sample-window change
turns that original failure into PASS. Refresh feedback alone is not the rate;
the second result comes from consecutive real per-surface presentation events.

Measured-frame **host-observed** submit-to-known-fence latency was mean
5.811170 / max 10.055079 ms in the first run, and mean 5.501946 / max 6.987326 ms
in the second. These are host CLOCK_MONOTONIC intervals, not isolated GPU timers.
The camera-reader change and reduced co-tenant load were actor-reported. The
comparison is consistent with CPU/scheduling pressure affecting this two-slot
path; it does not isolate causation or qualify concurrent camera CV. Client
enqueue margins use an **assumed** 7 ms repaint window: first run had three
negative margins versus four missed vblanks; second had none, minimum +1.968503 ms.
Those advisory numbers do not prove when Weston processed a request.

Both runs balanced 333 source imports/releases, producer pushes/pulls/releases,
167/166 target commits/releases and final role removal/sync/private teardown.
There were eleven distinct recurring source storage identities in each capture.
Endpoint CRC/guard checks passed and the producer reached EOS. The actor records
the same Weston/Cog generations before/after, and reports a user-authorized,
watched presentation. The client itself did not measure another client's
replacement presentation. These per-test-client feedback records are also
**not a resident kiosk/browser FPS counter**.

**Both frozen clean-kernel gates remain STOP:** the 893-page CMA warning recurred
in each run. Each sample set reports 128 MiB total CMA and a lowest sampled free
value of 9,664 KiB. No kernel caller-stack/fallback diagnosis, clean-kernel PASS,
pool shrink, third target or CMA change follows from this package. Raw
`panel60_qualified=false` and overall frozen-manifest failure remain intact,
even though the second saved cadence criterion and external watched result pass.
The source-built cma256 image does not inherit this legacy-kernel qualification.

| Identity | SHA256 |
| --- | --- |
| Camera-active strict cadence STOP | `922ac401dbd272725f8a82be552acb887dbca10da7f086a31d48cfc0f5ddbff0` |
| Camera-stopped saved cadence PASS | `e2e5d32939f0bc87af0d0dbf2cffa90023144cbf075ada8bc6a1b2be32005241` |
| Same source patch for both runs | `26b1058c3faca33bfdf3b0905a908dfd06375a109572bdfcb525e569719d0bc1` |
| Same client ELF for both runs | `046cf2f8328c425144b584bac4a626c5313d09f16c39db545af5588c8462ed81` |

Original evidence: `agent-mail/gc520-visible-cadence-20261207/visible-capture/`
and `visible-capture-r2/`. The portable bundle preserves exact raw outputs and
separate actor context; host tests recompute the measured gaps and retain the
first STOP. No hardware is executed by this replay. Scope remains a short,
fullscreen video-only all-IDR window: not overlays/UI, camera CV coexistence,
long-run/thermal/soak behavior, arbitrary streams or a promoted image renderer.

The image-receipt plan's earlier unavailable snapshots are historical;
only the specific diagnostic tuples above advance. Generic/combined rotation,
generic decoded streaming/pool lifetime, general pitch/modifier/plane handling, generic CSC/layout combinations,
scanout/retirement, compositor integration and sustained 60 fps remain separate
rungs. Existing [whole-frame acceleration ownership](lumenos-compositor-design.md)
and the GC600 GL baseline remain in force. A backend must decline an unsupported
whole frame before submission; ambiguous submissions retain/quarantine leases,
never attempt a mixed partial-render fallback.

## Image bake plan: preserve the qualified baseline

1. Land this documentation/vector package independently of image behavior.
   Existing host CI can run its CPU tests. No device runner starts at build,
   firstboot, compositor startup, SSH login, or installer verification.
2. Once the serial owner freezes a transport release, cross-build its exact
   source with the source-built kernel UAPI/toolchain contract. Install a
   versioned diagnostic under `/opt/lumenos/gc520/<identity>/`, with source,
   license, ELF/hash and profile receipts. This is an optional diagnostic
   component, not a driver replacement or default renderer. Do not ship libGAL,
   galcore, vendor disassembly or unpinned generated executables.
3. Extend image/release receipts with exact source commit, toolchain, ELF hash,
   kernel/UAPI identity, hardware profile identity (including feature words),
   vector/evidence-package digests and narrow qualification scope. A metadata
   assertion is not authorization; external release pin and component-byte
   validation remain mandatory. Existing locks/receipts stay canonical, with
   no second installer or self-trusted manifest.
4. Keep graphics selection GC600 GL; no GC520 service, automatic probe-submit,
   render-node guessing or profile promotion. Device nodes are discovered and
   checked at runtime against the reviewed profile, not copied from this unit's
   card numbers. Read-only identification and writes/submits stay distinct.
5. After foreign-buffer/display rungs pass, a separately reviewed compositor
   adapter can consume the complete-frame seam and preserve fences/FD leases
   through actual KMS retirement. Requalify the rebuilt image and rerun the
   clean-build comparison when build inputs change. The frozen `5cb3587`
   reproducibility result does not automatically cover a new image recipe.

This increment implements none of steps 2–5 and does not alter the image builder.
The proposed field/check chain and implementation boundaries are expanded in
[the diagnostic receipt contract](lumenos-gc520-image-receipts.md); it remains
PLAN-only and does not promote foreign import or a renderer.

## Lemonshatter seam

The host installer can explain the graphics scope, retain reviewed release
component identities, and prepare host files without owning DRM. It must not
turn a saved PASS, a profile dropdown, or a supplied receipt into a live GPU
capability. Target kernel/profile match, full display qualification, signed or
externally pinned release data, and actual device/write support remain distinct.

The parallel frontend slice adds only a read-only installation notice. It
offers no GC520 selector, submit action, new IPC command, device writer, or
claim that a connected unit was probed. The existing host-file preparation
capability remains unchanged. Future receipt display should show source and
scope alongside the release pin; live activation requires a separately reviewed
target service and explicit core integration outside the standing HOLD.

`restore.rs`, `lib.rs`, `sdp/*`, `main.rs`, `tools/gc520/transport/*`, and the
bring-up log are untouched by this lane. No hardware work is included.
