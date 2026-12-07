/* SPDX-License-Identifier: MIT */
#include "native.h"
#include "linux/dma-buf.h"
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

void lx_init(struct lx_context *c,const struct lt_ops *gpu,const struct lm_owner_ops *owner,const struct ld_producer *producer,
             uint8_t *before,uint8_t *after,uint8_t *expected)
{
 memset(c,0,sizeof(*c));lm_init(&c->target,gpu,owner);c->producer=*producer;c->source.fd=-1;
 c->before=before;c->after=after;c->expected=expected;
}
int lx_cleanup(struct lx_context *c)
{
 int e,error;
 if(c->target.gpu.state==LT_QUARANTINED || c->target.gpu.state==LT_ATTEMPTED || c->target.gpu.state==LT_INFLIGHT)return -EBUSY;
 error=lm_cleanup(&c->target);
 /* This flag marks an attempted acquisition, not successful ownership: the
  * producer may fail AFTER pulling a sample/duplicating its fd/mapping it. */
 if(c->acquire_attempted && !c->release_called){c->release_called=1;e=c->producer.release(c->producer.user);c->release_error=e;
  if(e && !error)error=e;}
 return error;
}
int lx_execute(struct lx_context *c,struct lx_result *r)
{
 struct lp_context *g;struct drm_prime_handle target={0},source={0};struct drm_etnaviv_gem_submit submit={0};
 struct sync_file_info fence={0};uint64_t now=0;int e=0,completed=0;
 if(!c || !r)return -EINVAL;
 g=&c->target.gpu;if(c->used || g->state!=LT_NEW || g->cleanup_called)return -EALREADY;
 c->used=1;memset(r,0,sizeof(*r));r->source.fd=-1;
 if(!c->producer.acquire || !c->producer.snapshot || !c->producer.release || !g->ops.open_render || !g->ops.request ||
    !g->ops.close_fd || !g->ops.unmap || !g->ops.now_ns || !g->ops.wait_fd || !c->target.owner.open || !c->target.owner.request ||
    !c->target.owner.extent || !c->target.owner.map || !c->target.owner.unmap || !c->target.owner.close || !c->target.owner.sync || !c->target.owner.barrier ||
    !separate(c->before,LD_PACKED_BYTES,c->after,LD_PACKED_BYTES) || !separate(c->before,LD_PACKED_BYTES,c->expected,LM_TARGET_BYTES) ||
    !separate(c->after,LD_PACKED_BYTES,c->expected,LM_TARGET_BYTES)){r->state=LT_FAILED;r->error=-EINVAL;return -EINVAL;}
 r->stage=1;g->fd=g->ops.open_render(g->ops.user,"/dev/dri/renderD128");if(g->fd<0){e=g->fd;g->fd=-1;goto done;}g->state=LT_OPEN;
 r->stage=2;e=identify(g,&r->owner.identity);if(e)goto done;
 r->stage=3;e=lx_owner_prepare(&c->target,&r->owner);if(e)goto done;
 r->stage=4;c->acquire_attempted=1;e=c->producer.acquire(c->producer.user,&c->source);r->source=c->source;if(e)goto done;
 r->stage=5;e=ld_validate(&c->source);if(e)goto done;
 e=c->producer.snapshot(c->producer.user,&c->source,c->before,LD_PACKED_BYTES);if(e)goto done;
 ++r->source_reads;r->source_crc=crc(c->before,LD_PACKED_BYTES);
 r->stage=6;e=ld_reference(c->before,LD_PACKED_BYTES,c->expected,LP_BO_BYTES);if(e)goto done;
 memset(c->expected+LP_BO_BYTES,0xa5,LM_TARGET_BYTES-LP_BO_BYTES);
 r->stage=7;target.fd=c->target.export_fd;e=request(g,DRM_IOCTL_PRIME_FD_TO_HANDLE,&target);if(e)goto done;
 if(!target.handle){e=-EPROTO;goto done;}g->bo[0].handle=target.handle;++r->target_imports;
 r->stage=8;source.fd=c->source.fd;e=request(g,DRM_IOCTL_PRIME_FD_TO_HANDLE,&source);if(e)goto done;
 if(!source.handle || source.handle==target.handle){e=-EPROTO;goto done;}g->bo[1].handle=source.handle;++r->source_imports;
 r->stage=9;e=ld_build(&c->source,source.handle,target.handle,&c->packet);if(e)goto done;
 r->packet_words=c->packet.record.word_count;r->bands=LP_BANDS;g->state=LT_PREPARED;
 submit.pipe=r->owner.identity.core;submit.exec_state=ETNA_PIPE_2D;submit.nr_bos=c->packet.nr_bos;submit.nr_relocs=c->packet.nr_relocs;
 submit.stream_size=c->packet.record.word_count*4u;submit.bos=(uint64_t)(uintptr_t)c->packet.bos;
 submit.relocs=(uint64_t)(uintptr_t)c->packet.relocs;submit.stream=(uint64_t)(uintptr_t)c->packet.record.words;
 submit.flags=ETNA_SUBMIT_FENCE_FD_OUT;submit.fence_fd=-1;
 r->stage=10;g->state=LT_ATTEMPTED;r->submit_attempts=1;e=request(g,DRM_IOCTL_ETNAVIV_GEM_SUBMIT,&submit);if(e)goto uncertain;
 if(submit.fence_fd<0 || submit.fence_fd==g->fd || submit.fence_fd==c->source.fd ||
    submit.fence_fd==c->target.owner_fd || submit.fence_fd==c->target.export_fd){e=-EPROTO;goto uncertain;}
 g->fence_fd=submit.fence_fd;g->state=LT_INFLIGHT;
 r->stage=11;e=g->ops.now_ns(g->ops.user,&now);if(e)goto uncertain;
 if(now>UINT64_MAX-500000000ull){e=-EOVERFLOW;goto uncertain;}
 e=g->ops.wait_fd(g->ops.user,g->fence_fd,now+500000000ull);if(e)goto uncertain;
 r->stage=12;e=g->ops.request(g->ops.user,g->fence_fd,SYNC_IOC_FILE_INFO,&fence);if(e)goto uncertain;
 r->fence_checked=1;r->fence_status=fence.status;if(fence.status!=1){e=-EIO;goto uncertain;}
 g->state=LT_COMPLETED;completed=1;
 r->stage=13;e=c->target.owner.sync(c->target.owner.user,c->target.export_fd,DMA_BUF_SYNC_START|DMA_BUF_SYNC_READ);if(e)goto done;
 ++r->owner.read_start;c->target.owner.barrier(c->target.owner.user);
 r->owner.view[0].crc32=crc(c->target.owner_map,LM_TARGET_BYTES);
 for(uint32_t at=0;at<LM_TARGET_BYTES;++at){uint8_t actual=((const volatile uint8_t *)c->target.owner_map)[at];
  if(actual!=c->expected[at]){struct lp_view *v=&r->owner.view[0];++v->mismatches;if(lp_guard(0,at))++v->guard_mismatches;
   if(v->sample_count<LP_SAMPLES)v->samples[v->sample_count++]=(struct lp_sample){at,c->expected[at],actual};}}
 r->owner.view[0].bytes=LM_TARGET_BYTES;r->owner.view[0].match=!r->owner.view[0].mismatches;
 c->target.owner.barrier(c->target.owner.user);
 e=c->target.owner.sync(c->target.owner.user,c->target.export_fd,DMA_BUF_SYNC_END|DMA_BUF_SYNC_READ);if(e)goto done;++r->owner.read_end;
 r->stage=14;e=c->producer.snapshot(c->producer.user,&c->source,c->after,LD_PACKED_BYTES);if(e)goto done;++r->source_reads;
 r->source_unchanged=!memcmp(c->before,c->after,LD_PACKED_BYTES);r->bytes_compared=LM_TARGET_BYTES+LD_PACKED_BYTES;
 r->pixel_match=r->owner.view[0].match && r->source_unchanged;if(!r->pixel_match)e=-EBADMSG;
 goto done;
uncertain:
 g->state=LT_QUARANTINED;r->state=g->state;r->error=e;return e;
done:
 r->stage=e?r->stage:15;r->error=e;r->cleanup_error=lx_cleanup(c);r->release_error=c->release_error;
 if(!e && r->cleanup_error)e=r->cleanup_error;
 r->error=e;g->state=(!e && completed)?LT_RETIRED:LT_FAILED;r->state=g->state;if(!e)r->stage=16;return e;
}
