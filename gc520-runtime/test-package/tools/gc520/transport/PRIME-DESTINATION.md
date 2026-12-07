# A2a: same-device cross-client PRIME destination COPY

Explicit prime-copy-destination selector/result131075 is a DISTINCT one-shot
from sourcecase131074. Producer/exporterA initializes the target onA under
CPU_PREP/FINI then exportsCLOEXEC|RDWR; independentB imports it. B owns source,
never CPUinitializes the imported target, and submits one unchangedAR24COPY.
After known successfulfence, B reads both4KiBbuffers; A then CPU_PREP READs
its own exported mapping, captures the4KiBGPUresult andCPU_FINIs. Allthree
views must match. Producer readback is separate4096B; base8192Bcomparison
plus producerduplicateview yields aggregate12288B (onlytwo physical BOs).

The resource provider is role1source/role2target, both COPY-only fixedfixtures.
No arbitraryCLI fd, allocatorfallback, VPU/foreign exporter, CSC/rotation,
scanout or compositor hook. Oldsource selector and owned fixtures remain.
The same-device DRMshortcut may reuse the originalcached GEM; no foreignWC
cache or KMSbuffermodifier qualification is implied. Destination scope means
anotherclient sees bytes, not displaypresentability.

All exporter/importer mappings/handles/fds retained to retirement; on any
ambiguous submit/wait/status quarantine retains wholegraph withoutcleanup,
retry,reuse or reset. Additional exporter READ is forbidden untilknownfence.
Stale exporter view and exporterFINI failure are separately reported, even
if importer readback matches. Newbounded primeJSONcap30000 accommodates
three fixedsnapshots; oldownedJSONcap20000unchanged. No arbitrarymemorydump.

SourceCRC2044969099; targetANDexporterCRC442182194, allfixed4KiB. RuntimePASS
also requires exports1/imports1/producer_initialized1, producer_matchtrue,
producer_readback_bytes4096/producer_fini_error0/fencechecked1/status1,
basebytes8192/aggregate12288, exactprofile/no newfaults/healthyobserverpanel.
RAM-only can faultsharedgraphics. Review + agreed user-watched/tone-first
session before any device run; targetrunner compiled-only here. No automatic
source/destination pair or nextcase. Prefix/artifactSHA distinct fromoldbinary.
