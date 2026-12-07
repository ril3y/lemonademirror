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
| **`0x12980` and `0x129a0`** (CSC paths) | the source pitch: 64 in the small CSC cases, `LP_SOURCE_PITCH`=1088 on the panel packet | **No**: beyond pinned rnndb (which ends at `0x12970`) | **only source**: the vendor emitter writes them through a plain register writer (VA `0xa2340`); described as "high pitch/factor" | ❌ vendor-only, must be re-derived or dropped |
| 16-px-wide band split for rotated blits | 120 bands along the 1920-px destination axis | not documented publicly | the vendor worker splits rotated blits into 16-px bands | ⚠️ needs re-derivation |
| Rotation: "full-rotation flag leaves width only, no legacy bit16" | encoding choice | partly (rnndb fields) | vendor writer behaviour | ⚠️ verify with measurement |
| PE_CONTROL = 0 (normal 601 path) | 0 | the register and fields are public | vendor database row (PE20=1, no force-YUV) used to pick this branch | ✅ the value is the public default; the rationale cites measurement |
| `COLOR_MULTIPLY_MODES` bit 21 | **not set** | — | vendor static shows a conditional OR | ✅ deliberately excluded |

**The repo is clean of vendor material.** No vendor binaries, disassembly
(`.S`), Ghidra exports or headers are in git history. The disassembly and
export files live only in local `agent-mail/gc520-*-static*` directories and
must never be published. `tools/gc520/transport/vendor/` holds only Linux UAPI
headers (GPL-2.0 WITH Linux-syscall-note / MIT).

**Licence sweep:** 43 of 45 tracked `.c/.h/.py` files under `tools/gc520`
carry SPDX headers. Missing: `query-cores.py`, `uapi-check.c` (add an MIT
header). Also missing is the UAPI `drm.h`/`drm_mode.h`, which keep their
upstream licence text. Note that **most of the proven transport is not yet
committed** to the repo; it lives in agent-mail handoffs. Any public library
must be built from a reviewed, committed tree.

## How to clear the ⚠️/❌ items (black-box re-derivation, no vendor input)

Convert each item to *our own silicon measurement*, which is the norm upstream
etnaviv accepts. Each is an invisible, RAM-only GPU rung: no panel change,
byte-exact oracle, same runner discipline.

1. **`0x12980`/`0x129a0`:** run the proven CSC case with those two writes
   **omitted**, then with other values. Caveat (from codex): after earlier jobs
   the GPU may keep the old register values, so a pass with the writes omitted
   doesn't prove they're unnecessary from a cold state. The test matrix must
   state this uncertainty explicitly, for example by testing first after a
   fresh boot or after writing a deliberately wrong value. If the output stays byte-exact, drop
   them. If not, document the measured effect as our observation, for example
   "pitch factor; output wrong without it", with captures.

   **Measured (2026-12-07, invisible RAM runs, owned buffers only):**
   - Small CSC: control → omit `0x12980` → omit `0x129a0` → omit both. All
     four byte-exact, with no kernel lines (captures e0aa12fd → c1637bf9 →
     11bf466d → f7145ed5).
   - Cross-history: the panel CSC job (which writes 1088 to both registers),
     then small CSC with both writes omitted. Both byte-exact (captures
     ba263079 → 0770f7ce).
   - What this does and doesn't show: the output is the same after a job that
     wrote 1088 to these registers as after one that wrote 64. It does NOT show
     the registers are unused. 64 (0x40) and 1088 (0x440) differ only in bit 10,
     and the hardware may keep or reset these registers in ways we can't see.
   - Decision: keep the writes in the product, documented as "seen in NXP's
     driver; output unchanged when omitted after a 64 or 1088 predecessor on
     this hardware; meaning unknown". The riskier 128-value probe is deferred.
   - Evidence: agent-mail/gc520-provenance-omit-runner-20261207/runs and
     agent-mail/gc520-provenance-cross-history-20261207/runs (private).
2. **IDLE padding:** run with 0, 1 and 3 padding writes over many submissions
   (hang/fault/dmesg watch). Keep the minimum that's stable, justified by our
   data.
3. **Band width:** test rotated blits at band widths of 8, 16, 32 and full,
   checking correctness. Document the measured limit.
4. **Rotation bit16:** A/B the legacy bit on the qualified case.

After these, every register write has a public name or our own measurement as
its source. The vendor analysis becomes historical corroboration that can be
stated honestly in a cover letter ("vendor driver behaviour was consulted for
debugging; all submitted facts are independently measured"), or omitted if
maintainers prefer black-box only. Raise this with maintainers before
submitting.

## Status
Gate 0 **not yet passed**. It's blocked on re-derivation runs 1–4 plus the
two-file SPDX fix. Steps 1–3 of the upstream plan stay blocked until then.
