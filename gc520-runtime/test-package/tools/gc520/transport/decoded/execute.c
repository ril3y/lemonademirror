/* SPDX-License-Identifier: MIT */
#include "decoded.h"
#include "linux/sync_file.h"
#include <errno.h>
#include <limits.h>
#include <string.h>
static int request(struct lp_context *c,unsigned long op,void *arg)
{return c->ops.request(c->ops.user,c->fd,op,arg);}
static int param(struct lp_context *c,uint32_t core,uint32_t p,uint64_t *v)
{struct drm_etnaviv_param a={core,p,0};int e=request(c,DRM_IOCTL_ETNAVIV_GET_PARAM,&a);if(!e)*v=a.value;return e;}
static int identify(struct lp_context *c,struct ld_result *r)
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
static int prep(struct lp_context *c,uint32_t h,uint32_t op,uint64_t deadline)
{
    struct drm_etnaviv_gem_cpu_prep a={0};unsigned retries=0;int e;
    a.handle=h;a.op=op;a.timeout.tv_sec=(int64_t)(deadline/1000000000u);a.timeout.tv_nsec=(int64_t)(deadline%1000000000u);
    do{e=request(c,DRM_IOCTL_ETNAVIV_GEM_CPU_PREP,&a);}while(e==-EINTR && ++retries<4u);
    return e;
}
static int fini(struct lp_context *c,uint32_t h)
{struct drm_etnaviv_gem_cpu_fini a={h,0};return request(c,DRM_IOCTL_ETNAVIV_GEM_CPU_FINI,&a);}
static uint32_t crc(const uint8_t *p,size_t bytes)
{
    uint32_t table[256],value=UINT32_MAX;unsigned i,j;
    for(i=0;i<256u;++i){uint32_t n=i;for(j=0;j<8u;++j)n=(n>>1)^((n&1u)?0xedb88320u:0u);table[i]=n;}
    for(size_t at=0;at<bytes;++at)value=(value>>8)^table[(value^p[at])&255u];
    return ~value;
}
static int separate(const uint8_t *a,size_t an,const uint8_t *b,size_t bn)
{
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return a && b && x<=UINTPTR_MAX-an && y<=UINTPTR_MAX-bn && (x+an<=y || y+bn<=x);
}
void ld_init(struct ld_context *c,const struct lt_ops *ops,const struct ld_producer *producer,
             uint8_t *before,uint8_t *after,uint8_t *expected)
{
    if(!c)return;
    memset(c,0,sizeof(*c));lp_init(&c->gpu,ops);
    if(producer)c->producer=*producer;
    c->source.fd=-1;c->before=before;c->after=after;c->expected=expected;
}
int ld_cleanup(struct ld_context *c)
{
    int e,err;
    if(!c)return -EINVAL;
    /* Imported GEM reference and its producer lease form one lifetime. */
    if(c->gpu.state==LT_QUARANTINED || c->gpu.state==LT_ATTEMPTED || c->gpu.state==LT_INFLIGHT)return -EBUSY;
    err=lp_cleanup(&c->gpu);
    if(c->acquired && !c->release_called){
        c->release_called=1;e=c->producer.release(c->producer.user);c->release_error=e;
        if(e && !err)err=e;
    }
    return err;
}
int ld_execute(struct ld_context *c,struct lt_packet *packet,struct ld_result *r)
{
    struct lp_context *g;struct drm_prime_handle prime={0};
    struct drm_etnaviv_gem_new alloc={LP_BO_BYTES,ETNA_BO_CACHED|ETNA_BO_FORCE_MMU,0};
    struct drm_etnaviv_gem_info info={0};struct drm_etnaviv_gem_submit submit={0};
    struct sync_file_info fence={0};uint64_t now=0,deadline=0;int e=0,completed=0;
    if(!c || !r)return -EINVAL;
    memset(r,0,sizeof(*r));r->source.fd=-1;g=&c->gpu;
    if(g->state!=LT_NEW || g->cleanup_called){r->error=-EALREADY;r->state=g->state;return -EALREADY;}
    if(!packet || !c->before || !c->after || !c->expected ||
       !separate(c->before,LD_PACKED_BYTES,c->after,LD_PACKED_BYTES) ||
       !separate(c->before,LD_PACKED_BYTES,c->expected,LP_BO_BYTES) ||
       !separate(c->after,LD_PACKED_BYTES,c->expected,LP_BO_BYTES) ||
       !c->producer.acquire || !c->producer.snapshot || !c->producer.release ||
       !g->ops.open_render || !g->ops.close_fd || !g->ops.request ||
       !g->ops.map || !g->ops.unmap || !g->ops.now_ns || !g->ops.wait_fd){r->error=-EINVAL;return -EINVAL;}
    r->stage=1;g->fd=g->ops.open_render(g->ops.user,"/dev/dri/renderD128");
    if(g->fd<0){e=g->fd;g->fd=-1;goto done;}g->state=LT_OPEN;
    r->stage=2;e=identify(g,r);if(e)goto done;
    r->stage=3;c->acquired=1;e=c->producer.acquire(c->producer.user,&c->source);
    r->source=c->source;if(e)goto done;
    r->stage=4;e=ld_validate(&c->source);if(e)goto done;
    r->stage=5;e=c->producer.snapshot(c->producer.user,&c->source,c->before,LD_PACKED_BYTES);if(e)goto done;
    ++r->source_reads;r->source_crc32=crc(c->before,LD_PACKED_BYTES);
    r->stage=6;e=ld_reference(c->before,LD_PACKED_BYTES,c->expected,LP_BO_BYTES);if(e)goto done;
    r->stage=7;e=g->ops.now_ns(g->ops.user,&now);if(e)goto done;
    if(now>UINT64_MAX-5000000000ull){e=-EOVERFLOW;goto done;}deadline=now+5000000000ull;
    r->stage=8;e=request(g,DRM_IOCTL_ETNAVIV_GEM_NEW,&alloc);if(e)goto done;
    if(!alloc.handle){e=-EPROTO;goto done;}g->bo[0].handle=alloc.handle;++r->owned_allocations;
    r->stage=9;info.handle=alloc.handle;e=request(g,DRM_IOCTL_ETNAVIV_GEM_INFO,&info);if(e)goto done;
    if(info.offset%4096u || info.offset>(uint64_t)INT64_MAX-LP_BO_BYTES){e=-EINVAL;goto done;}
    r->stage=10;e=g->ops.map(g->ops.user,g->fd,info.offset,LP_BO_BYTES,&g->bo[0].map);if(e)goto done;
    if(!g->bo[0].map){e=-EFAULT;goto done;}++r->target_mappings;
    r->stage=11;e=prep(g,alloc.handle,ETNA_PREP_WRITE,deadline);if(e)goto done;
    memset(g->bo[0].map,0xa5,LP_BO_BYTES);
    r->stage=12;e=fini(g,alloc.handle);if(e)goto done;
    r->stage=13;prime.fd=c->source.fd;e=request(g,DRM_IOCTL_PRIME_FD_TO_HANDLE,&prime);if(e)goto done;
    if(!prime.handle || prime.handle==alloc.handle){e=-EPROTO;goto done;}
    g->bo[1].handle=prime.handle;++r->prime_imports;g->state=LT_ALLOCATED;
    /* Never GEM_NEW/map/initialize the source in the importer. Its only GPU
     * access is READ through this exact producer FD's PRIME handle. */
    r->stage=14;e=ld_build(&c->source,prime.handle,alloc.handle,packet);if(e)goto done;
    r->packet_words=packet->record.word_count;r->bands=LP_BANDS;g->state=LT_PREPARED;
    submit.pipe=r->core;submit.exec_state=ETNA_PIPE_2D;submit.nr_bos=packet->nr_bos;
    submit.nr_relocs=packet->nr_relocs;submit.stream_size=packet->record.word_count*4u;
    submit.bos=(uint64_t)(uintptr_t)packet->bos;submit.relocs=(uint64_t)(uintptr_t)packet->relocs;
    submit.stream=(uint64_t)(uintptr_t)packet->record.words;submit.flags=ETNA_SUBMIT_FENCE_FD_OUT;submit.fence_fd=-1;
    r->stage=15;g->state=LT_ATTEMPTED;r->submit_attempts=1;
    e=request(g,DRM_IOCTL_ETNAVIV_GEM_SUBMIT,&submit);if(e)goto uncertain;
    if(submit.fence_fd<0 || submit.fence_fd==g->fd || submit.fence_fd==c->source.fd){e=-EPROTO;goto uncertain;}
    g->fence_fd=submit.fence_fd;g->state=LT_INFLIGHT;
    r->stage=16;e=g->ops.now_ns(g->ops.user,&now);if(e)goto uncertain;
    if(now>UINT64_MAX-500000000ull){e=-EOVERFLOW;goto uncertain;}
    r->stage=17;e=g->ops.wait_fd(g->ops.user,g->fence_fd,now+500000000ull);if(e)goto uncertain;
    r->stage=18;e=g->ops.request(g->ops.user,g->fence_fd,SYNC_IOC_FILE_INFO,&fence);if(e)goto uncertain;
    r->fence_checked=1;r->fence_status=fence.status;if(fence.status!=1){e=-EIO;goto uncertain;}
    completed=1;g->state=LT_COMPLETED;
    r->stage=19;e=g->ops.now_ns(g->ops.user,&now);if(e)goto done;
    if(now>UINT64_MAX-5000000000ull){e=-EOVERFLOW;goto done;}deadline=now+5000000000ull;
    r->stage=20;e=prep(g,alloc.handle,ETNA_PREP_READ,deadline);if(e)goto done;
    r->target_crc32=crc(g->bo[0].map,LP_BO_BYTES);
    for(uint32_t at=0;at<LP_BO_BYTES;++at)if(((const uint8_t *)g->bo[0].map)[at]!=c->expected[at]){
        ++r->target_mismatches;if(lp_guard(0,at))++r->target_guard_mismatches;
    }
    r->bytes_compared=LP_BO_BYTES;
    r->stage=21;e=fini(g,alloc.handle);if(e)goto done;
    r->stage=22;e=c->producer.snapshot(c->producer.user,&c->source,c->after,LD_PACKED_BYTES);if(e)goto done;
    ++r->source_reads;r->bytes_compared+=LD_PACKED_BYTES;
    r->source_unchanged=!memcmp(c->before,c->after,LD_PACKED_BYTES);
    r->pixel_match=!r->target_mismatches && r->source_unchanged;
    if(!r->pixel_match)e=-EBADMSG;
    goto done;
uncertain:
    g->state=LT_QUARANTINED;r->error=e;r->state=g->state;return e;
done:
    r->error=e;r->cleanup_error=ld_cleanup(c);r->producer_release_error=c->release_error;
    if(!e && r->cleanup_error)e=r->cleanup_error;
    r->error=e;g->state=(!e && completed)?LT_RETIRED:LT_FAILED;r->state=g->state;
    return e;
}
