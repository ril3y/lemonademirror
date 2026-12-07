# Owned CSC chroma diagnostic (new case327682)

Offline-only proposal. Not a CSC implementation promotion. Original smokeFAILED:
source byte-exact,208 drawn target bytes different by1, guards clean, successful
fence/cleanup and reported kernel/UI healthy. Six plausible601 CPU models had
agreed on that constant-UV input; hardware differed. Their consensus was never
an exhaustive hardware guarantee. No model/oracle/tolerance is changed here.

This separate component changes ONLY fixture content and the named case. Its
lc_build packet and execute/Linux lifecycle are byte-identical source copies of
the prior smoke. Same32x8, two owned4KiB BOs, Y+256,UV+1024,stride64,target+64/
pitch128,104words, sorted188/196/204 kernel relocations. Same exact customer0+
13word gate, implicit sync, successful fence requirement, CPU_PREP/FINI and
quarantine/refusal policy. No blending/rotation/scale/import/decode/scanout.
All original smoke/transport/panel/timing/M0 files remain unchanged.

64chroma cells, four luma samples per2x2 cell:
- chroma row0: U-only16codes, V128; Y32/96/160/224.
- row1: V-only16codes, U128; same fourY.
- row2: U=V128 and64Y samples covering16..235.
- row3:16coupledU/V pairs and Y16/81/145/235.
Sweep16,32,63,64,95,96,127,128,129,160,191,192,223,224,239,240 includes neutral
boundaries and useful slopes. Source padding/gaps remain poison0x5a. Target
guards0xa5. Source CRC1283268094, standard M0-reference targetCRC383485839.
Source SHA dc46261a5adbc2885b9529a136355b5df7e9c0220627776f1d64b495ddb47aab;
reference target SHA3b850ac4fcd4f2b657e7b6d5cbae81b943a52c18c7274790425c5c3d6c7fd7a7.

Why separate axes: constantUV cannot distinguish coefficients from bias or
rounding. Neutral chroma isolates luma and offset-related color casts. U-only
and V-only isolate the chroma terms, mixed pairs cross-check green's two terms
and clipping. FourY per cell improve observations away from clamped endpoints.
This is a bounded diagnostic grid, not exhaustive256U/V coverage. Adjacent
chroma changes can also expose interpolation/siting behavior; do not call every
small deviation rounding. Inspect all individual pixel rows before fitting.

The standard M0 601 reference remains untouched and is still used by the device
comparison. A mismatch is state8/-74/exit1 with BOTH fullBO snapshots retained
before cleanup, not a PASS. Successful diagnostic acquisition requires known
fence1, clean cleanup, unchanged source, complete snapshots, consistent state/
CRC/match fields, clean guards and external kernel/UI health. It can be valid
DATA while the CSC operation FAILS. verify_matrix.py reports COMPLETE, never
CSC qualification. No automatic retry or oracle update, regardless of model fit.

Same one-submit500ms fence,12s operator watchdog, replacement clean env and
watched/tone-first protocol. No device run in make/check, even ARM/help/binfmt.
New device name le2d-csc-matrix-device; fixed CLI case nv12-601-chroma-matrix.
387native+387ASan/UBSan fake assertions and35ARMUAPI assertions are offline
only. ASan/UBSan checks use detect_leaks=0 (LSan cannot run under sandboxptrace).
The fake tests model standard M0 arithmetic; they do not qualify GPU conversion.

Handoff models.py freezes16 hypotheses before capture: three standard601
coefficient families, floor/round and chroma center128/127.5, plus four limited
integer fits from the first constantUV capture. These are candidates only, not
an exhaustive family or adopted oracle. Full4096B predicted outputs, hashes and
reporter distinguish exact matches; fit on one matrix still needs independent
frozen prediction/validation before a general model claim. All colored/neutral
pixel rows are exported, not hidden behind CRC. Existing GC600/default gates and
all held files remain untouched.
