# OVER matrix diagnostic -- proposal, not execution approval

Source arithmetic remains portable round255. CLEAR/COPY/legacyOVER fixtures
and their CRCs stay unchanged. `LT_CASE_OVER_MATRIX=0x10003` is a diagnostic
fixture ID; its frame contains exactly ONE `LE2D_OVER` (3), AR24->AR24,
opacity255. Unsupported rotation/CSC/scale/import/global opacity still decline.

8x96 image, offset64/stride32, two owned4096B GEM BOs. Each of256 source alpha
values occurs3times, against dstalpha86,254,255. Source/destination are always
premultiplied. Draw/clip covers768 pixels; target prefix64B+tail960B and all
source bytes are compared/captured. One submit, no loop/escalation. Source
format/alpha/ROP/cache state and transport policy are unchanged; only6 recorded
geometry value words differ from legacyOVER. Geometry is a changed condition:
if no model fits, do not assume the old tiny/clipped path behaves identically.

The purpose is to distinguish predeclared quantization hypotheses. As2/Ad86
predicts alpha87 for normalized floor255 versus86 for twoQ8 variants; As2/Ad254
predicts254 versus253 for opaque-endpoint versus monotone variants. A complete
matrix tests many other combinations too. Existing12pixel capture fits all3,
so ordinary floor255 alone is NOT an established oracle correction.

The existing compare/reference result is intentionally retained. A target
return1/state8/-EBADMSG with known successful fence and full consistent BO
snapshots may supply the needed arithmetic data; it is NOT silently declared
a driver pass. Quarantine/timeouts/signals/faults STOP, no retry/reset/reuse.
Candidate exact numerical models are compared OFFLINE, not used to change
expected output after seeing a device run. New ELF is compiled only by Codex;
no device execution, staging, kernel/held-core or profile changes here.
