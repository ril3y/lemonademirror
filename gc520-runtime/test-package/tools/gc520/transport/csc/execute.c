/* SPDX-License-Identifier: MIT */
#include "csc.h"
#include "linux/sync_file.h"
#include <errno.h>
#include <string.h>
#include <limits.h>
static int request(struct lt_context *c,unsigned long op,void *arg)
{return c->ops.request(c->ops.user,c->fd,op,arg);}
static int param(struct lt_context *c,uint32_t core,uint32_t p,uint64_t *v)
{
    struct drm_etnaviv_param a={core,p,0};int e=request(c,DRM_IOCTL_ETNAVIV_GET_PARAM,&a);
    if(!e)*v=a.value;
    return e;
}
static int identify(struct lt_context *c,struct lt_result *r)
{
    /* This observed profile is distinct from the conditional customer0x204 hwdb
     * entry. No flags are forced, and no operation is thereby qualified. */
    static const uint32_t observed_features[13]={0xe02c7ecau, 0xe9399effu, 0xfe1fb2dbu, 0xceff0080u, 0x10000005u, 0x00000000u, 0x00020000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u};
    char name[32]={0};struct drm_version v={0};uint32_t i,found=0;
    v.name=name;v.name_len=sizeof(name);
    if(request(c,DRM_IOCTL_VERSION,&v))return -ENODEV;
    if(v.name_len!=7 || memcmp(name,"etnaviv",7))return -ENODEV;
    for(i=0;i<ETNA_MAX_PIPES;++i){
        uint64_t m;int e=param(c,i,ETNAVIV_PARAM_GPU_MODEL,&m);
        if(e==-ENXIO)continue;
        if(e)return e;
        if(m==0x520u){++found;r->core=i;r->model=m;}
    }
    if(found!=1)return -ENODEV;
    if(param(c,r->core,ETNAVIV_PARAM_GPU_REVISION,&r->revision) ||
       param(c,r->core,ETNAVIV_PARAM_GPU_PRODUCT_ID,&r->product) ||
       param(c,r->core,ETNAVIV_PARAM_GPU_CUSTOMER_ID,&r->customer) ||
       param(c,r->core,ETNAVIV_PARAM_GPU_ECO_ID,&r->eco))return -ENODEV;
    if(r->revision!=0x5341u || r->product!=0x5202u || r->customer!=0u || r->eco)return -ENODEV;
    for(i=0;i<13;++i){uint64_t x;
        if(param(c,r->core,ETNAVIV_PARAM_GPU_FEATURES_0+i,&x) || x>UINT32_MAX)return -ENODEV;
        r->features[i]=(uint32_t)x;
        if(r->features[i]!=observed_features[i])return -ENODEV;
    }
    if(!(r->features[0]&LT_FEATURE_2D) || !(r->features[1]&LT_FEATURE_PE20) ||
        (r->features[0]&(0x4u|0x04000000u)))return -ENODEV;
    return 0;
}
static int prep(struct lt_context *c,uint32_t handle,uint32_t op,uint64_t deadline)
{
    struct drm_etnaviv_gem_cpu_prep a={0};int e;unsigned retries=0;
    a.handle=handle;a.op=op;a.timeout.tv_sec=(int64_t)(deadline/1000000000u);
    a.timeout.tv_nsec=(int64_t)(deadline%1000000000u);
    do{e=request(c,DRM_IOCTL_ETNAVIV_GEM_CPU_PREP,&a);}while(e==-EINTR && ++retries<4u);
    return e;
}
static int fini(struct lt_context *c,uint32_t h)
{struct drm_etnaviv_gem_cpu_fini a={h,0};return request(c,DRM_IOCTL_ETNAVIV_GEM_CPU_FINI,&a);}
int lc_cleanup(struct lt_context *c)
{
    if(!c)return -EINVAL;
    if(c->state==LT_ATTEMPTED || c->state==LT_INFLIGHT || c->state==LT_QUARANTINED)return -EBUSY;
    return lt_cleanup(c);
}
int lc_execute(struct lt_context *c,const char *path,uint32_t timeout_ms,struct lt_result *r)
{
    struct lt_fixture f;struct lt_packet packet;struct lt_binding b[2];
    struct drm_etnaviv_gem_submit a={0};struct sync_file_info info={0};
    uint64_t now,deadline;int e=0;unsigned i;int completed=0,match=1;
    if(!c || !r)return -EINVAL;
    memset(r,0,sizeof(*r));r->bo_match[0]=-1;r->bo_match[1]=-1;
    if(c->state!=LT_NEW || c->cleanup_called){r->error=-EALREADY;r->state=c->state;return -EALREADY;}
    if(!path || !c->ops.open_render || !c->ops.close_fd || !c->ops.request ||
       !c->ops.map || !c->ops.unmap || !c->ops.now_ns || !c->ops.wait_fd ||
       timeout_ms!=500u || c->prime_role || strcmp(path,"/dev/dri/renderD128") || lc_fixture(&f)){r->error=-EINVAL;return -EINVAL;}
    e=c->ops.now_ns(c->ops.user,&now);if(e)goto end;
    if(now>UINT64_MAX-5000000000ull){e=-EOVERFLOW;goto end;}
    deadline=now+5000000000ull; /* setup/readback CPU_PREP absolute upper budget */
    c->fd=c->ops.open_render(c->ops.user,path);if(c->fd<0){e=c->fd;c->fd=-1;goto end;}
    c->state=LT_OPEN;
    e=identify(c,r);if(e)goto end;
    for(i=0;i<2;++i){
        struct drm_etnaviv_gem_new n={LT_BO_BYTES,ETNA_BO_CACHED|ETNA_BO_FORCE_MMU,0};
        struct drm_etnaviv_gem_info m={0};
        e=request(c,DRM_IOCTL_ETNAVIV_GEM_NEW,&n);
        if(e)goto end;
        if(!n.handle || (i && n.handle==c->bo[0].handle)){e=-EINVAL;goto end;}
        c->bo[i].handle=n.handle;m.handle=n.handle;
        e=request(c,DRM_IOCTL_ETNAVIV_GEM_INFO,&m);if(e)goto end;
        if(m.offset%4096u || m.offset>(uint64_t)INT64_MAX-LT_BO_BYTES){e=-EINVAL;goto end;}
        e=c->ops.map(c->ops.user,c->fd,m.offset,LT_BO_BYTES,&c->bo[i].map);if(e)goto end;
        if(!c->bo[i].map){e=-EINVAL;goto end;}
        e=prep(c,n.handle,ETNA_PREP_WRITE,deadline);if(e)goto end;
        memcpy(c->bo[i].map,i?f.source:f.initial,LT_BO_BYTES);
        e=fini(c,n.handle);if(e)goto end;
        b[i]=(struct lt_binding){i+1u,1,LT_BO_BYTES,n.handle};
    }
    c->state=LT_ALLOCATED;e=lc_build(&f.frame,b,2,&packet);if(e)goto end;
    c->state=LT_PREPARED;
    a.pipe=r->core;a.exec_state=ETNA_PIPE_2D;a.nr_bos=packet.nr_bos;a.nr_relocs=packet.nr_relocs;
    a.stream_size=packet.record.word_count*4u;
    a.bos=(uint64_t)(uintptr_t)packet.bos;a.relocs=(uint64_t)(uintptr_t)packet.relocs;
    a.stream=(uint64_t)(uintptr_t)packet.record.words;a.flags=ETNA_SUBMIT_FENCE_FD_OUT;a.fence_fd=-1;
    c->state=LT_ATTEMPTED;
    e=request(c,DRM_IOCTL_ETNAVIV_GEM_SUBMIT,&a); /* NEVER retry on EINTR */
    if(e)goto uncertain;
    if(a.fence_fd<0 || a.fence_fd==c->fd ||
       a.fence_fd==c->producer_fd || a.fence_fd==c->dmabuf_fd){e=-EPROTO;goto uncertain;}
    c->fence_fd=a.fence_fd;c->state=LT_INFLIGHT;
    e=c->ops.now_ns(c->ops.user,&now);if(e)goto uncertain;
    if(now>UINT64_MAX-(uint64_t)timeout_ms*1000000u){e=-EOVERFLOW;goto uncertain;}
    e=c->ops.wait_fd(c->ops.user,c->fence_fd,now+(uint64_t)timeout_ms*1000000u);if(e)goto uncertain;
    e=c->ops.request(c->ops.user,c->fence_fd,SYNC_IOC_FILE_INFO,&info);if(e)goto uncertain;
    r->fence_checked=1;r->fence_status=info.status;
    if(info.status!=1){e=-EIO;goto uncertain;}
    completed=1;c->state=LT_COMPLETED;
    e=c->ops.now_ns(c->ops.user,&now);if(e)goto end;
    if(now>UINT64_MAX-1000000000u){e=-EOVERFLOW;goto end;}deadline=now+1000000000u;
    for(i=0;i<2;++i){int finish;
        e=prep(c,c->bo[i].handle,ETNA_PREP_READ,deadline);if(e)goto end;
        /* Freeze a bounded snapshot inside the existing CPU_PREP READ window.
         * Compare, CRC and serialized bytes all refer to this same snapshot. */
        memcpy(r->actual[i],c->bo[i].map,LT_BO_BYTES);r->captured_bo_bytes[i]=LT_BO_BYTES;
        r->bo_match[i]=memcmp(r->actual[i],i?f.source:f.expected,LT_BO_BYTES)==0;
        if(!r->bo_match[i])match=0;
        r->crc32[i]=lt_crc32(r->actual[i],LT_BO_BYTES);r->bytes_compared+=LT_BO_BYTES;
        finish=fini(c,c->bo[i].handle);
        if(finish){r->readback_fini_error=finish;e=finish;goto end;}
    }
    r->pixel_match=match;
    if(!match){r->comparison_failed=1;e=-EBADMSG;}
    goto end;
uncertain:
    c->state=LT_QUARANTINED;r->error=e;r->state=c->state;return e;
end:
    r->error=e;r->cleanup_error=lc_cleanup(c);
    if(!e && r->cleanup_error)e=r->cleanup_error;
    r->error=e;
    c->state=(!e && completed)?LT_RETIRED:LT_FAILED;r->state=c->state;
    return e;
}
