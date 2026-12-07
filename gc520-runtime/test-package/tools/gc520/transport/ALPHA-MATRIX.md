# Complementary destination-alpha diagnostic (host-built, unqualified)

Explicit selector --case over-alpha-matrix, result ID65540 (not an M0 op).
The prior over-matrix selector/fixture and clear/copy/over remain unchanged.
This case uses sourcealphas2/64/128 against all256destinationalphas each.
The source/initial pixels follow the previous matrix's premultiplied pattern.
The same8x96 AR24 images, offset64/pitch32, two owned4096BBOs, singleOVER
opacity255/fullrect remain. Its packet is BYTE-IDENTICAL to the first matrix.
Only input pixels and the explicit diagnostic case selector differ.

Portable round255 reference UNCHANGED. Nominal sourceCRC289321260,
initial2825344707, expected3715821098. Full8192B readback/snapshots required.
This tests new arithmetic predictions on independent Ad values; a state8/
EBADMSG snapshot is data, not a driver pass. No tolerance/oracle/register
change. Bit21 remains0. Model fitting a prior capture is not independent proof.

No import/rotation/CSC/scale/scanout, no raw packet input or retry/reset.
Identity/submit/relocations/cache/fence/quarantine code unchanged. New fixture
is covered by the full callback-fault/profile/quarantine host sweeps and
independent Python full-byte parity. Target runner is compile-only here.
Independent source/artifact review and user-watched/tone-first authorization
are required for any target run. RAM-only can still fault shared graphics.
