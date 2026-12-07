# A2a: same-device cross-client PRIME source COPY

Explicit --case prime-copy-source (result ID131074) opens two independent
verified etnaviv render files. Consumer owns the target; producer creates
and initializes4KiBsource with its own CPU_PREP/FINI, then exportsCLOEXEC|RDWR
DMA-BUF. Consumer imports viaPRIME_FD_TO_HANDLE and never initializes/writes
that source onCPU. One existing AR24COPY uses imported handleREAD and owned
targetREAD|WRITE, sorted/dedupedrelocs/presumed0/implicit sync. No fallback.

This is not foreign VPU import: same-device DRM PRIME can return the original
GEM object. No NV12/rotation/CSC/scanout/importedDEST/Wayland client enabled.
Fixed source/target fixture, no CLI-supplied fd or metadata. Legacy fixtures
and portable math stay unchanged. SOURCECRC2044969099/TARGET442182194.

Exact customer0/13words checked for BOTH opens. Keep producer GEM/map/file,
exportfd, imported handle/consumer map/file and target until known fence
status1. Quarantine retains the full graph, no cleanup/reuse/retry/reset;
outerprocess exit is not GPU cancellation. Normal cleanup releases mappings,
file-local handles and fd ownership once. New fence collision checks include
producer/export descriptors. Source is only initialized on producer.

Host mock has independent file-local handle namespaces, producer cached view
and shared backing, export/import leases; producerFINI commits shareddata.
It refuses consumer sourceWRITE and duplicate owned allocation fallback.
Checks include callback faults, owner identity+13words, bad fd/handle/alias,
wrong source backing, cleanup, source corruption and11 ambiguous job/fence
paths. Defaultcheck executes only guarded native fake; target compiled only.

All capture bytes fixed-size4096B, after successfulfence/READwindow. New
serializer emits same-device-cross-client-source scope and actual import/
export/producer-init counters. Any failed setup, data mismatch, kernelfault,
watchdog/quarantine or observer display issue ->STOP, no auto-nextcase.
User-watched/tone-first authorization and independent artifact review remain
required. A RAM-only job can fault shared graphics. No performance or generic
backend qualification from this test. ImportedDEST needs a separate case.
