/* SPDX-License-Identifier: MIT */
#include "le2d_transport.h"
#include "linux/sync_file.h"
#include <stddef.h>
#include <sys/time.h>
#include <time.h>
#include "linux/videodev2.h"
#include "linux/dma-buf.h"
_Static_assert(sizeof(void *)==8,"64-bit native or ARM64 only");
_Static_assert(sizeof(struct drm_etnaviv_gem_submit)==72,"submit ABI");
_Static_assert(offsetof(struct drm_etnaviv_gem_submit,stream)==40,"stream offset");
_Static_assert(offsetof(struct drm_etnaviv_gem_submit,fence_fd)==52,"fence offset");
_Static_assert(sizeof(struct drm_etnaviv_gem_submit_bo)==16,"BO ABI");
_Static_assert(sizeof(struct drm_etnaviv_gem_submit_reloc)==24,"reloc ABI");
_Static_assert(offsetof(struct drm_etnaviv_gem_submit_reloc,reloc_offset)==8,"reloc offset");
_Static_assert(sizeof(struct drm_etnaviv_gem_cpu_prep)==24,"prep ABI");
_Static_assert(sizeof(struct drm_etnaviv_param)==16,"param ABI");
_Static_assert(sizeof(struct sync_file_info)==56,"syncfile ABI");
_Static_assert(ETNA_PIPE_2D==1,"exec state");
_Static_assert(DRM_IOCTL_ETNAVIV_GEM_SUBMIT==0xc0486446ul,"ioctl wire encoding");
_Static_assert(LE2D_READ==ETNA_SUBMIT_BO_READ,"read access map");
_Static_assert(LE2D_WRITE==ETNA_SUBMIT_BO_WRITE,"write access map");
_Static_assert(sizeof(struct drm_version)==64,"DRM version ABI");
_Static_assert(offsetof(struct drm_version,name)==24,"DRM name pointer ABI");

_Static_assert(sizeof(struct drm_prime_handle)==12,"PRIME ABI");
_Static_assert(offsetof(struct drm_prime_handle,fd)==8,"PRIME fd offset");
_Static_assert(DRM_IOCTL_PRIME_HANDLE_TO_FD==0xc00c642dul,"PRIME export ioctl");
_Static_assert(DRM_IOCTL_PRIME_FD_TO_HANDLE==0xc00c642eul,"PRIME import ioctl");

_Static_assert(sizeof(struct v4l2_capability)==104,"V4L2 capability ABI");
_Static_assert(sizeof(struct v4l2_format)==208,"V4L2 format ABI");
_Static_assert(sizeof(struct v4l2_requestbuffers)==20,"V4L2 REQBUFS ABI");
_Static_assert(sizeof(struct v4l2_buffer)==88,"V4L2 buffer ABI");
_Static_assert(sizeof(struct v4l2_plane)==64,"V4L2 plane ABI");
_Static_assert(sizeof(struct v4l2_exportbuffer)==64,"V4L2 EXPBUF ABI");
_Static_assert(sizeof(struct dma_buf_sync)==8,"DMA-BUF sync ABI");
_Static_assert(VIDIOC_QUERYCAP==0x80685600ul,"QUERYCAP ioctl wire");
_Static_assert(VIDIOC_S_FMT==0xc0d05605ul,"S_FMT ioctl wire");
_Static_assert(VIDIOC_REQBUFS==0xc0145608ul,"REQBUFS ioctl wire");
_Static_assert(VIDIOC_QUERYBUF==0xc0585609ul,"QUERYBUF ioctl wire");
_Static_assert(VIDIOC_EXPBUF==0xc0405610ul,"EXPBUF ioctl wire");
_Static_assert(DMA_BUF_IOCTL_SYNC==0x40086200ul,"DMA-BUF sync ioctl wire");
_Static_assert(V4L2_PIX_FMT_H264_SLICE==0x34363253u,"S264 format");
_Static_assert(V4L2_PIX_FMT_NV12==0x3231564eu,"NV12 format");
