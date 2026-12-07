# Full-size owned NV12 CSC + CCW correctness candidate

NEW fixed full-size experiment, not a benchmark or scanout client. The small
32x16NV12->16x32AR24 joint DRAW passed byte-exact on the measured profile;
separate full-size AR24 rotation/120band heap transport passed earlier. Their
combination at newdimensions/pitches remains unqualified until this capture.
GenericM0/default/image/readiness are unchanged.

Sourcevisible1080x1920 NV12linear, Yoffset256,UVoffset2093056, bothpitches1088.
The physical source WIDTH register is1080, not padded bytepitch1088. Target
AR24physical1920x1080,+64,pitch7680,CCW sourceangle4/dest0.120logical16wide
bands cover1920x1080 exactly; no stretch/blend/mirror. Each band retains the
qualified originX=bandleft/drawrect/bandpadding family. Source601limitedmode0,
UVorder0,sourceformat17,plane-factorstates1088.1774words/3sortedrelocs188/196/
204 forY+256,target+64,UV+2093056,oneSUBMIT. No new registerfamily/workaround.
Oneframe/120DRAWs is not proof of internalphysicalpasscount or performance.

Both BO allocations remain8298496B, exactly the previously qualified heap
size. This deliberately avoids changing resource-lifetime/mapping sizes while
qualifying NV12 geometry. Only3110400sourcebytes are active:2073600Y+1036800UV.
PaddedYplane2088960B,UVplane1044480B,end3137536. Sourcepadding/plane-gap/
unusedtail remain0x5a; the entire8298496B is filled and compared. Sourceguard
classification is layout-aware, including8paddingbytes perrow. Targetactive
8294400B,[64,8294464),guards64+4032. Allocation/comparedbyte counts are NOT
GPUtraffic measurements. Actual producer-sized/imported buffers remain later.

The selected conditionalcustomer0 vendor validator needs64-byte plane bases,
8-byte strides,positive16bitdimensions. Proposed bases/pitches pass. Width1080
is NOT32-aligned; the stronger32width branches are gated by other private
feature values and not selected in this traced exactrow. Do not turn this
conditional static observation into universal NV12 alignment support. The
explicit width/pitch separation and newlargeUVrange need actual qualification.

CPUfixture is deterministic O(1) perbyte. Y=(13x+7y+17(x>>3)+19(y>>2))mod256;
U=(29cx+17cy+3(cx>>4)+11)mod256;V=(11cx+31cy+5(cy>>4)+23)mod256. Fourcorner
2x2YUV blocks mark red/green/blue/yellow. ClampY16..235,UV16..240,thenQ8
(298,410,-101,-209,519)+128/outputclip,A255. Targetinverse mapping sx1079-dy,
sy=dx matches independentPython FORWARD conversion+CCW and externalNumPy/scalar
oracle byte-exact. Sourcepadding/gaps and everypixel independently checked.

Source8298496B CRC1748131220,SHA
c571f4394fd4911cda200b5e78cdbad6dde4d6e630c625f7c3ed80daeec67948.
Target8298496B CRC3052559025,SHA
57e7555790eb009194a4ca71d46e92260ab540a670585562a5b4709b45ac3b94.
Complete files frozen BEFOREcapture. SourcevisibleY/UV layout is part of this
fixture, not a decodedVPUframe or arbitrarystride contract. BT709/fullrange,
odd crops,othermodifiers/producerlifetimes are not qualified by601limited.

Large execute.c control path is identical to qualified heaptransport, except
ONE diagnostic predicate: sourceguard counting uses the newlayout helper.
Initialization,profile,allocation/mapping/cacheepochs,oneSUBMIT/fence/status,
uncertaintyquarantine/cleanup are unchanged. Linux backend is byte-identical;
source helpers/profile/cleanup body identities are recorded externally.
No direct KMS/master/seat/service/compositor/VPU/camera/import call exists.

One500ms subsequent finite fencewait+SYNCstatus1. Beforeknowncompletion any
submit/wait/status/clock uncertainty quarantines BOTHleases; no retry/readback/
reuse/explicitteardown/reset. Knowncompleted errors maycleanup safely butfail.
Full16596992B comparisons/CRC run within balancedCPU_PREP READ epochs.32bounded
mismatchsamples/view survive cleanup; no huge rawsnapshots are serialized.
Comparison/CRC/sample use the same byte read. No hidden timing loop.

Offlinechecks include2149native+2149ASan/UBSan assertions,35ARMUAPI+8geometry
compileassertions,full1774word/3relocmutations,secondplane/layout/profile negatives,
allcallbackfaults/10uncertainty modes and sourceY/UVpadding/guard corruption.
LSanoff under sandboxptrace. Nativefake only; ARMcompiled/staticreviewed, never
run bymake/check/help/binfmt. C/Python/independentNumPy scalar fullbyte parity
and120band bounds/coverage checks pass; these do not prove GPU correctness.

FixedCLI nv12-601-ccw-panel,500ms; exactmanifest12s watchdog/cleanenv/stagedSHA/
freshprofile/context+kernel/ownerbaseline and watched/tone-first protocol.
RAMjobs can faultsharedgraphics; watchdog/exit is not GPUcancellation. No
hardware/staging/action byCodex. Generic gpu_qualifiedfalse/scanoutfalse remain.
A passqualifies ONEfixedownedfullsizecommandedjointcase, not throughput,
producer/import/scanout/panel60fps. Timing is a separate later artifact after
correctness. GC600 default and all heldfiles remain unchanged.
