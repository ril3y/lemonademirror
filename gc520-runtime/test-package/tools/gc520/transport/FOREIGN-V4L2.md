# A2b: unqueued V4L2 foreign allocator SOURCE memory test

Explicit v4l2-copy-source selector/result196610. Newprivate /dev/video1
HantroG1 context, exactdriver/card/bus/version6.18.60 gate, no camera/video0.
SetS264OUTPUT64x64 then NV12CAPTURE64x64, oneplane/pitch64/sizeimage7200.
REQBUFS MMAP count1/flags0; reject countchange/noncoherentflags. QUERYBUF
index0/plane0 mustbeunqueued/undone/empty, length7200 and nooffset.
EXPBUF CLOEXEC|RDWR; retain V4L2queuefile/exportfd/importhandle/maps/target.
NO QBUF/DQBUF/STREAMON/STREAMOFF/request/decode operations exist inallowlist.

This is a memory allocator test, NOT a decodedNV12 frame. CPUinitializes
ONLY first4096B of its unqueuedbuffer with knownAR24fixture (8x6,pitch32,
offset64), not a guessed NV12image conversion. AllocationformatNV12 and
arenaformatAR24 are separatelyreported. QUERYBUF reports logical7200B.
Allocator backing is separately page-aligned (8192B on4KiB pages). The logical
GPUview/readback is only initialized4096Bprefix. Neverread/
dump remainingallocation. No codecjob/producerframe/colorimetry/CSCclaim.

CPUproducer map usesexportfd+DMA_BUF_SYNC START/END WRITE. Consumeretnaviv
imports realforeign fd (not ownGEM shortcut) and usesunchangedAR24COPY78word
packet. Importedsource gets NO CPUinitialization byconsumer. Targetremains
ownedcachedGEM. Afterknownfencestatus1, sourceCPUread usesETNA PREP/FINI for
reservation/symmetry AND exporterDMA_BUF_SYNC START/END READ aroundsnapshot;
no assumption ETNAWC PREP flushes caches. GPUtarget/sourceprefix mustmatch
frozenfullbytes. No allocatorfallback or arbitraryCLI fds/metadata.

In stagedsource zeroREQBUFSflags choosescoherentalloc; Hantro usesvb2-dma-contig
and exporter mmaps viaDMA APIattrs. Itsbegin/end_cpu_access callbacksare
no-ops: syncioctl isn't a magicflush. Followingexporter coherentmappingcontract
isnecessary, and this testqualifies only thatspecificforeignallocator/prefix.
NOT decoder-produced-data completion/lifetime, NV12scanout/CSC, allforeign
cachemodes or60fps. Live dirtykernel sourceequivalence not asserted.

Any uncertainjob/fence retainsENTIREforeignleasegraph withno free/close/unmap/
retry/reuse/reset. No V4L2queue release whileuncertain; normalpostfence or
prejobfailure closesqueuefile+exportfd afterimport resources. CPUcacheend
errors distinct fromwrongpixels; knowncompletedjob cancleanupwithfailure.
Onlyoneuser-watched/tone-first invocation afterreview. RAM-only/allocator
operations can affectsharedsystem, no display/master/seat action intended.

NewUAPI headers are official6.18.60 headers_install outputs with SPDX/syscall
notes and raw/processed sourcehashes, no hand-redeclared structs. No kernel
implementation linked. Headerprocessor built/executed nativeHOST only.

## H264 allocation-size correction

The first device attempt returned ENOTSUP before export/import/initialization
or submission. It did not test foreign import. Its result omitted returned
format fields, so the exact live gate was not observable. Staged Hantro
hantro_try_fmt adds hantro_h264_mv_size for non-postprocessed H264 NV12:
6144 image bytes + (64 * 4 * 4 + 32) MV/sync bytes = 7200 sizeimage.
The revised gate requires exactly7200, pitch64, oneplane,64x64; QUERYBUF must
report exactly7200 logical-plane bytes; backing is separately page-aligned.
The unchanged COPY arena is still only
the first4096 initialized bytes, with 12pixels read by the job. No codec job
or decoded frame exists. This corrects an erroneous policy expectation,
not the GPU packet or pixel oracle.

foreign_stage reports the last ATTEMPTED step:1open,2QUERYCAP,3S_FMT OUTPUT,
4S_FMT CAPTURE,5REQBUFS,6QUERYBUF,7EXPBUF,8mmap,9writeepoch,10PRIMEimport,
11ready. Both returned S_FMT structures are captured even if the ioctl or
validation fails. Stage11 means allocation helper ready, NOT fencecomplete.
Partial export-before-initialize failures are serializable; imports still
require producer initialization. All callback faults now exercise serializer.
No pre-submit failure is reclassified as a GPU failure or retried.

## QUERYBUF logical length correction

The revised live attempt returned S_FMT sizeimage7200 and QUERYBUF length7200,
then our stage6 validation rejected it before EXPBUF (stage7). This definitively
identifies a second client expectation defect, not an export or GPU failure.
videobuf2-core stores plane_sizes in vb->planes[].length; allocation receives
PAGE_ALIGN(length) without overwriting that logical field. videobuf2-v4l2
copies psrc->length to QUERYBUF pdst->length. vb2-dma-contig DMA-BUF export uses
the allocator buf->size separately. Those quantities must not be conflated.
The corrected exact QUERYBUF check equals the negotiated7200 sizeimage.
The same first4096B arena is initialized/read; real_map still fstats the exported
object independently before mapping. No assumption that QUERYBUF exposes page
padding, and no new read of allocation padding. allocation_plane_bytes in JSON
means QUERYBUF logical length, NOT measured physical backing size. A rounded
8192 QUERYBUF return is rejected by this narrow profile. No operation/packet,
identity, deadline, fence, cache epoch, mapping or lease policy changed.
