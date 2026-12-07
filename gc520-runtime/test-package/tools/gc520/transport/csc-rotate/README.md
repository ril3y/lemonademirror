# Fixed owned NV12 CSC + CCW experiment (case393217)

NEW joint-operation hypothesis, hardware UNQUALIFIED. Standalone32x8 NV12
BT601-limited conversion and separate AR24 CCW rotation passed on the exact
profile. That does not prove their combination. GenericM0 still declines
this frame; no feature/default/profile readiness or image integration changes.

Physical sourceNV12 32x16, Y+256,UV+2048,bothstrides64 in one4KiB BO.
Physical targetAR24 16x32,+64,pitch64 in another4KiB BO. One16wide logicalband,
512pixels,128chroma2x2cells. Sourcephysicalwidth/height32/16, target16/32,
sourceanglefield4(C historicallyvendorenum1),destangle0,no mirrors. Absolute
logicalsourceorigin0,size16x32; clip/draw16x32. No stretching/scaling/blending.
SRC_SIZE is documented ignored for regularBIT_BLT: it is retained from the
reviewed convention, not used as a hardware bounds guarantee.

104words, oneDRAW,3sorted kernelrelocs188/196/204 forY+256,target+64,UV+2048.
Same sourceformat17/normal601UV PE_CONTROL0,pitches64,pitchfactorstates64,
COPYROP0xCC,reset/dither/flush/padding family. SourceREAD,targetREAD|WRITE,
presumed0,implicit sync,no softpin/userptr/PRIME. No userspace intermediateRGB
GPUbuffer or separate conversionjob: onlysource+target BOs. A futurepass would
show one commanded jointoperation, not prove internal physicalpasscount or
performance. No new modebits/cacheworkarounds/coefficient writes guessed.

## Static grounding

Pinned libGAL75bba34b... normalBIT_BLT2 path is worker0xa8288→setup0xa9060→
SINGLE-sourcewriter0xb8808. Earlier0xbabf8 is multisource, not the sole basis.
Normalwriter writes NV12UVaddress/stride AND then physicalsourceheight/angle
in the same path; also highpitchfactorstates12980/129a0. Privateformat504maps
PE20format17 and skipsVplane. Fullrotationflag leaves widthONLY (no legacybit16).
The exactcustomer0 conditionalvendordatabase path selects flags1 and source
validator accepts proposed256/2048bases,pitches64,width32,height16. Numeric
featureIDs came from THISbinary's getter/constructor, not oldvendorheadernames.
No NV12-specificangle/heightban or additionaljointfield found WITHIN inspected
setter/validator/Blit/writerbranches. Generalcaller/cache/tile alternatives
are not exhaustively executed; no vendor runtime query/featureoverride occurs.

Sourcecontract records SHA+originalELFVAs and externalfile-only evidence.
These rawGhidra/GNU records are NOT REA-native Evidence. No vendorblob/code
executes or is copied into this implementation. Publicrnndb and separately
qualifiedstate families corroborate fields; jointqualification needs capture.

## Frozen asymmetric CPU fixture

Xorshift32seed0x43435234 supplies perUVcellU/V then4Y rawbytes. Fourcorner2x2
blocks overwrite with canonicalYUV red/green/blue/yellow. Source padding/gaps
stay0x5a; targetguards0xa5. C inversegeometry sx31-dy,sy=dx is checked against
independentPython FORWARD mapping dx=sy,dy31-sx and externalNumPyrot90.
CSC clampsY16..235/UV16..240 thenQ8(298,410,-101,-209,519)+128/outputclip,
A255, exactly the separately validatedboundedmodel. All512 sourcepixels map
bijectively;128 UVgroups remainintact2x2. CW andunrotated-order alternatives
are diagnosticonly; no automaticangle/UVretry.

SourceCRC3368645937,SHA
 ae8307ca19a3148e4632255d363b42ff9da49b67af9ecfc23d20401124201073.
TargetCRC2005692926,SHA
 4359a6845f4c03f6bd2e4c9b6532d9dc21ccb6cd75e44f23eeb336b0d35cfac8.
All4096source+4096targetbytes inclguards frozen BEFOREcapture. Targetactive
range64..2111; prefix64/tail1984 untouched. SourceYlast1247,UVlast2527.
Two4KiB ownedBOs suffice, no planeoverlap. IndependentC/Python/NumPy review
agrees allbytes and sourcegrounded104word/3reloc roles, no staticdefect.

execute.c/Linux are byte-identical to priorowned4KiB path. Exactcustomer0+
13features selected byGET_PARAM,notnode/coreorder. BalancedCPU_PREP/FINI,
oneSUBMIT(no retry),finite500msfence thenSYNCstatus1. Uncertainty BEFOREknown
completion quarantines BOTHleases; no readback/reuse/unmap/GEM_CLOSE/reset.
Knownwrongpixels state8/-74 capture bothBOs beforecleanup. Global
 gpu_qualifiedfalse/scanoutfalse remain. No decodedproducer/import/fencehandoff,
odd-crop/sitingwithinterpolation,fullsize,timing,presentation or60fps claim.

FixedCLI nv12-601-ccw-owned, exact500ms. Devicecompiledonly, neverexec by
make/check/help/binfmt. Guardednativefake391assertions +391ASan/UBSan,
35ARMUAPI assertions, savedcheckers andpre-executionrefusals; LSanoff under
sandboxptrace. Fakeemulator FORWARD map vsinversefixture is specification
consistency, not hardwareproof. Established operatorreview/watched/tonefirst
protocol applies even forRAM-only (sharedgraphics canfault). No GPUmaster,
seat,service,compositor,camera,VPU or hardware action byCodex.
