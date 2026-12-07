# rnndb documentation note: COLOR_MULTIPLY_MODES bit 21 remains unknown

Scope: etna_viv `ee40262d76532dc89ede9a97412ea00fb6ce20c9`,
[`rnndb/state_2d.xml`](https://github.com/etnaviv/etna_viv/blob/ee40262d76532dc89ede9a97412ea00fb6ce20c9/rnndb/state_2d.xml),
SHA256 `2848ba4786ca60e14e33c32dd11a59f542bbf68cbfa667d1795399bf7c65651a`.
This is a pinned-source observation, not a statement about every later revision.

The `2D_COLOR_MULTIPLY_MODES` bitset describes source premultiply (bit 0),
destination premultiply (4), source global premultiply (8..9), and destination
demultiply (20). Its single-source register is DE `0x12d0`. Bit 21 is not defined
in that snapshot. The shared bitset also appears in multisource register arrays;
our evidence does not qualify those paths.

The local static analysis of one unit's vendor libGAL (SHA256
`75bba34bce586d64ab07e1784820ecc5fdaf34ba4c9d47120f096ae0edf096a9`)
observed an internal single-source emitter OR `0x00200000` into this register
when the four caller multiply modes were zero. This is a static conditional
code-path observation, not an observed vendor runtime packet. The local
`gc520-vendor-static-20261206/FINDINGS.md` and `static-report.json` identities
are recorded in `evidence.json`; vendor code/disassembly is not redistributed.

Our measured OVER captures used `COLOR_MULTIPLY_MODES=0`,
`ALPHA_CONTROL=1`, `ALPHA_MODES=0x31000000`. Their integer RGB and alpha outputs
are fully matched by the expanded-alpha model without setting bit 21.

An upstream documentation proposal can record the unknown observed mask and
ask for corroborating traces. It must not name this a rounding control, enable
it in generated packets, or claim a feature/workaround flag. There is no
single-bit A/B silicon measurement, semantic decoding, or safety evidence
for toggling it. A functional bitfield name, generated-header change, or Mesa
state change should wait for that evidence. No rnndb register patch is included.
