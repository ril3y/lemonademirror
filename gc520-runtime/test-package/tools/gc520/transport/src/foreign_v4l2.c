/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include "le2d_transport.h"
#include <sys/time.h>
#include <time.h>
#include "linux/videodev2.h"
#include "linux/dma-buf.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
static int req(struct lt_context *c,int fd,unsigned long op,void *a)
{return c->ops.request(c->ops.user,fd,op,a);}
int lt_foreign_sync(struct lt_context *c,uint64_t flags)
{
    struct dma_buf_sync s={flags};int e;
    if(!c || c->prime_role!=3 || c->dmabuf_fd<0 || !c->ops.request ||
       !c->producer_bo.map || c->foreign_sync_error ||
       (flags!=(DMA_BUF_SYNC_START|DMA_BUF_SYNC_WRITE) && flags!=(DMA_BUF_SYNC_END|DMA_BUF_SYNC_WRITE) &&
        flags!=(DMA_BUF_SYNC_START|DMA_BUF_SYNC_READ) && flags!=(DMA_BUF_SYNC_END|DMA_BUF_SYNC_READ)))return -EINVAL;
    if(flags==(DMA_BUF_SYNC_START|DMA_BUF_SYNC_WRITE)){
        if(c->state!=LT_OPEN || c->producer_initialized || c->foreign_write_start || c->foreign_write_end)return -EINVAL;
    }else if(flags==(DMA_BUF_SYNC_END|DMA_BUF_SYNC_WRITE)){
        if(c->state!=LT_OPEN || c->producer_initialized || c->foreign_write_start!=1 || c->foreign_write_end)return -EINVAL;
    }else{
        if(c->state!=LT_COMPLETED || c->producer_initialized!=1 || c->foreign_write_start!=1 || c->foreign_write_end!=1)return -EINVAL;
        if(flags==(DMA_BUF_SYNC_START|DMA_BUF_SYNC_READ)){
            if(c->foreign_read_start || c->foreign_read_end)return -EINVAL;
        }else if(c->foreign_read_start!=1 || c->foreign_read_end)return -EINVAL;
    }
    e=req(c,c->dmabuf_fd,DMA_BUF_IOCTL_SYNC,&s);
    if(flags==(DMA_BUF_SYNC_START|DMA_BUF_SYNC_WRITE)){if(!e)++c->foreign_write_start;}
    else if(flags==(DMA_BUF_SYNC_END|DMA_BUF_SYNC_WRITE))++c->foreign_write_end;
    else if(flags==(DMA_BUF_SYNC_START|DMA_BUF_SYNC_READ)){if(!e)++c->foreign_read_start;}
    else ++c->foreign_read_end;
    if(e)c->foreign_sync_error=e;
    return e;
}
static int format(struct lt_context *c,uint32_t type,uint32_t fourcc,uint32_t *size)
{
    struct v4l2_format f={0};struct v4l2_pix_format_mplane *p=&f.fmt.pix_mp;int e;unsigned i=type==V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE?1u:0u;
    f.type=type;p->width=64;p->height=64;p->pixelformat=fourcc;p->field=V4L2_FIELD_NONE;
    c->foreign_stage=3u+i;
    e=req(c,c->producer_fd,VIDIOC_S_FMT,&f);
    c->foreign_formats[i].type=f.type;c->foreign_formats[i].width=p->width;c->foreign_formats[i].height=p->height;
    c->foreign_formats[i].fourcc=p->pixelformat;c->foreign_formats[i].field=p->field;c->foreign_formats[i].planes=p->num_planes;
    c->foreign_formats[i].pitch=p->plane_fmt[0].bytesperline;c->foreign_formats[i].sizeimage=p->plane_fmt[0].sizeimage;c->foreign_formats[i].error=e;
    if(e)return e;
    if(f.type!=type || p->width!=64 || p->height!=64 || p->pixelformat!=fourcc ||
       p->num_planes!=1 || p->field!=V4L2_FIELD_NONE || !p->plane_fmt[0].sizeimage || p->plane_fmt[0].sizeimage>LT_MAX_BYTES)return -ENOTSUP;
    *size=p->plane_fmt[0].sizeimage;
    if(type==V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE){
        c->foreign_width=p->width;c->foreign_height=p->height;c->foreign_fourcc=fourcc;
        c->foreign_pitch=p->plane_fmt[0].bytesperline;c->foreign_sizeimage=*size;
        /* 64x64 NV12 (6144) + H264 MV (64 * 4 * 4 + 32 = 1056). */
        if(c->foreign_pitch!=64 || *size!=7200)return -ENOTSUP;
    }
    return 0;
}
int lt_v4l2_source_make(struct lt_context *c,const uint8_t *source,uint64_t deadline,uint32_t *imported)
{
    struct v4l2_capability cap={0};struct v4l2_requestbuffers buffers={0};
    struct v4l2_buffer b={0};struct v4l2_plane planes[VIDEO_MAX_PLANES]={0};
    struct v4l2_exportbuffer export={0};struct drm_prime_handle in={0,0,-1};
    uint64_t now;uint32_t size=0;int fd,e;
    if(!c || !source || !imported)return -EINVAL;
    *imported=0;
    if(c->prime_role!=3 || c->state!=LT_OPEN || c->cleanup_called || c->fd<0 ||
       !c->bo[0].handle || !c->bo[0].map || c->producer_fd>=0 || c->dmabuf_fd>=0 ||
       c->producer_bo.map || c->producer_bo.handle || !c->ops.open_vpu ||
       !c->ops.request || !c->ops.map || !c->ops.now_ns)return -EINVAL;
    c->foreign_stage=1;
    fd=c->ops.open_vpu(c->ops.user,"/dev/video1");if(fd<0)return fd;
    if(fd==c->fd)return -EPROTO;
    c->producer_fd=fd;
    c->foreign_stage=2;
    e=req(c,fd,VIDIOC_QUERYCAP,&cap);if(e)return e;
    if(!memchr(cap.driver,0,sizeof(cap.driver)) || !memchr(cap.card,0,sizeof(cap.card)) || !memchr(cap.bus_info,0,sizeof(cap.bus_info)) ||
       strcmp((const char *)cap.driver,"hantro-vpu") || strcmp((const char *)cap.card,"nxp,imx8mm-vpu-g1-dec") ||
       strcmp((const char *)cap.bus_info,"platform:38300000.video-codec") || cap.version!=((6u<<16)|(18u<<8)|60u) || !(cap.capabilities&V4L2_CAP_DEVICE_CAPS) ||
       (cap.device_caps&(V4L2_CAP_STREAMING|V4L2_CAP_VIDEO_M2M_MPLANE))!=(V4L2_CAP_STREAMING|V4L2_CAP_VIDEO_M2M_MPLANE))return -ENODEV;
    e=format(c,V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE,V4L2_PIX_FMT_H264_SLICE,&size);if(e)return e;
    e=format(c,V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,V4L2_PIX_FMT_NV12,&size);if(e)return e;
    buffers.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;buffers.memory=V4L2_MEMORY_MMAP;buffers.count=1;
    c->foreign_stage=5;
    e=req(c,fd,VIDIOC_REQBUFS,&buffers);if(e)return e;
    c->foreign_buffers=buffers.count;if(buffers.count!=1 || buffers.flags || buffers.type!=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE || buffers.memory!=V4L2_MEMORY_MMAP)return -ENOTSUP;
    b.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;b.memory=V4L2_MEMORY_MMAP;b.length=VIDEO_MAX_PLANES;b.m.planes=planes;
    c->foreign_stage=6;
    e=req(c,fd,VIDIOC_QUERYBUF,&b);if(e)return e;
    c->foreign_plane_bytes=planes[0].length;
    if(b.type!=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE || b.memory!=V4L2_MEMORY_MMAP || b.index || b.length!=1 ||
       b.m.planes!=planes || planes[0].length!=size || planes[0].data_offset || planes[0].bytesused ||
       (b.flags&(V4L2_BUF_FLAG_QUEUED|V4L2_BUF_FLAG_DONE)))return -ENOTSUP;
    export.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;export.flags=O_CLOEXEC|O_RDWR;export.fd=-1;
    c->foreign_stage=7;
    e=req(c,fd,VIDIOC_EXPBUF,&export);if(e)return e;
    if(export.fd<0 || export.fd==c->fd || export.fd==fd)return -EPROTO;
    c->dmabuf_fd=export.fd;c->prime_exports=1;
    c->foreign_stage=8;
    e=c->ops.map(c->ops.user,c->dmabuf_fd,0,LT_BO_BYTES,&c->producer_bo.map);if(e)return e;
    if(!c->producer_bo.map)return -EFAULT;
    e=c->ops.now_ns(c->ops.user,&now);if(e)return e;if(now>=deadline)return -ETIMEDOUT;
    c->foreign_stage=9;
    e=lt_foreign_sync(c,DMA_BUF_SYNC_START|DMA_BUF_SYNC_WRITE);if(e)return e;
    /* Unqueued allocator memory, NOT decoded NV12: bounded AR24 fixture arena. */
    memcpy(c->producer_bo.map,source,LT_BO_BYTES);
    e=lt_foreign_sync(c,DMA_BUF_SYNC_END|DMA_BUF_SYNC_WRITE);if(e)return e;
    c->producer_initialized=1;in.fd=c->dmabuf_fd;
    c->foreign_stage=10;
    e=req(c,c->fd,DRM_IOCTL_PRIME_FD_TO_HANDLE,&in);if(e)return e;
    if(!in.handle || in.handle==c->bo[0].handle)return -EPROTO;
    *imported=in.handle;c->prime_imports=1;c->foreign_stage=11;return 0;
}
