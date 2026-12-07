# GC520 provenance audit: Gate 0 of the upstream plan (2026-12-07)

**Scope:** every GPU register write the proven 60 fps path can emit. The
source of truth is the frozen transport tree
`agent-mail/gc520-visible-cadence-20261207/fixed/tools/gc520/transport`
(patch `26b1058c`). That covers copy, OVER, rotation, CSC, CSC+rot90, the
panel ring and cadence. Method:
- extract every `LOAD_STATE` (count=1) header and value pair from all
  packet builders and golden packets
- map each address against the pinned public etna_viv rnndb
  (`ee40262d`, MIT)
- cross-check the vendor static-analysis notes (libGAL `75bba34b…`)

Extraction script: `scratchpad/prov_extract.py`. Raw table:
`scratchpad/prov_regs.json`.

Not legal advice. This records *where knowledge came from* so the owner and
upstream maintainers can judge it.

## Result

**43 register addresses are written.** 41 are named in the public rnndb, with
public field definitions. One more extraction hit (`0x0000`) is a false
positive from C source, not a packet write. **2 addresses exist only in the
vendor analysis.** A few *practices* (not registers) also came from the vendor
analysis.

| Item | What we emit | Public source? | Vendor-analysis role | Status |
|---|---|---|---|---|
| DE `0x1200–0x12ec` (src/dst address, stride, config, rotation config/height, ROT_ANGLE, ROP, clip, alpha, PE_CONTROL, dither, U-plane, etc.; 39 regs) | measured values | **Yes**: rnndb names and bitfields | corroboration only (format mapper, angle tables, Porter-Duff table) | ✅ publishable with public citations plus our measurements |
| GL `0x380c` FLUSH_CACHE = PE2D | 0x8 | **Yes**: rnndb; also used in xf86-video-armada | none needed | ✅ |
| `0x0004` written 3× with 0 after each draw ("IDLE_STATE padding") | 0 | the register name is public; **the padding practice is not** | the vendor worker/helper appends three per draw; we copied the pattern | ⚠️ needs re-derivation (below) |
| **`0x12980` and `0x129a0`** (CSC paths) | 64 in the small CSC cases, `LP_SOURCE_PITCH`=1088 on the panel packet; matching pitch does not establish register meaning | **No**: beyond pinned rnndb (which ends at `0x12970`) | **only source**: the vendor emitter writes them through a plain register writer (VA `0xa2340`); described as "high pitch/factor" | ⚠️ vendor-observed; scoped omission tests pass, semantics unknown; writes retained, rung 1 parked |
| 16-px-wide band split for rotated blits | 120 bands along the 1920-px destination axis | not documented publicly | the vendor worker splits rotated blits into 16-px bands | ⚠️ needs re-derivation |
| Rotation: "full-rotation flag leaves width only, no legacy bit16" | encoding choice | partly (rnndb fields) | vendor writer behaviour | ⚠️ verify with measurement |
| PE_CONTROL = 0 (normal 601 path) | 0 | the register and fields are public | vendor database row (PE20=1, no force-YUV) used to pick this branch | ✅ the value is the public default; the rationale cites measurement |
| `COLOR_MULTIPLY_MODES` bit 21 | **not set** | — | vendor static shows a conditional OR | ✅ deliberately excluded |

**The repo is clean of vendor material.** No vendor binaries, disassembly
(`.S`), Ghidra exports or headers are in git history. The disassembly and
export files live only in local `agent-mail/gc520-*-static*` directories and
must never be published. `tools/gc520/transport/vendor/` holds only Linux UAPI
headers (GPL-2.0 WITH Linux-syscall-note / MIT).

**Licence sweep update:** the project-file omissions in `query-cores.py` and
`uapi-check.c` have been fixed with MIT SPDX comments. Python AST and C
preprocessing were unchanged; neither helper was executed. Upstream UAPI
`drm.h`/`drm_mode.h` retain their upstream licence notices. The reviewed
product source is committed as `5e213f9`; historical diagnostic sources are
preserved separately in its source test package. This does not clear the
provenance or publication gates.

## How to clear the ⚠️/❌ items (black-box re-derivation, no vendor input)

Use bounded silicon measurements to establish scoped behavioral facts. They
do not guarantee upstream acceptance or erase the original knowledge source.
Each proposed rung is RAM-only: no panel takeover, byte-exact oracle, and the
same separately reviewed operator protocol.

1. **`0x12980`/`0x129a0` — parked with scoped measurements:** a small CSC
   control, omit-first, omit-second and omit-both each passed complete source
   and target byte comparisons after a predecessor emitting 64. The recorded
   capture chain is `e0aa12fd` -> `c1637bf9` -> `11bf466d` -> `f7145ed5`.
   A separate qualified owned panel CSC+CCW job then emitted 1088 to both
   addresses and passed all 16,596,992 reported byte comparisons (`ba263079`).
   The following small omit-both passed all 8192 retained source/target bytes
   (`0770f7ce`), linked to that exact panel stdout hash. Saved verifiers and
   checksum chains independently pass. External run logs report no new kernel
   lines and unchanged Weston 8462 / Cog 127081; this offline review did not
   independently observe the panel. Evidence and full hashes:
   `agent-mail/gc520-provenance-omit-runner-20261207/runs/` and
   `agent-mail/gc520-provenance-cross-history-20261207/runs/`.

   Accepted description: **vendor-observed writes; output measured insensitive
   to omission after recorded 64- and 1088-emitting predecessors on this exact
   small-CSC profile; semantics unknown**. The product retains the writes.
   This does not establish actual register retention, cold-state independence,
   irrelevance or complete semantics. Context handling, ignored/masked bits or
   equivalent values remain possible. 64 (0x40) and 1088 (0x440) differ only in
   bit 10; lower-bit sensitivity was not tested. The next small packet rewrites
   all other observed panel LOAD_STATE register addresses, narrowing named-state
   confounds without characterizing hidden state or context reset behavior.

   The 128 probe is deferred: its unmeasured-value risk is not justified for the
   current product, which keeps the measured values. No automatic probe, reset,
   cold-boot experiment or product removal follows from these passes. Rung 1
   is parked as an unresolved provenance item; it is not cleared for upstream.
2. **IDLE padding:** run with 0, 1 and 3 padding writes over many submissions
   (hang/fault/dmesg watch). Keep the minimum that's stable, justified by our
   data.
3. **Band width:** test rotated blits at band widths of 8, 16, 32 and full,
   checking correctness. Document the measured limit.
4. **Rotation bit16:** A/B the legacy bit on the qualified case.

Measurements can support precise claims about tested tuples; they do not
establish full register semantics or make the original vendor-analysis role
optional history. Preserve that provenance and discuss the actual source and
measurement record with maintainers before any submission. No publication or
upstream-ready clearance follows automatically from completing these rungs.

## Status
Gate 0 **not yet passed**. Rung 1 is parked with the scoped omission evidence
above; vendor provenance and unknown semantics remain explicit. Padding, band
extent and legacy-bit experiments remain unexecuted/deferred. The two project
SPDX omissions have been fixed. Current product values stay unchanged; source
publication or an upstream-ready claim still needs a separate provenance and
maintainer review. These measurements do not automatically turn vendor-only
knowledge into independently established register semantics.
