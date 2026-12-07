/* SPDX-License-Identifier: MIT */
#include "timing.h"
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

void lq_init(struct lq_context *c,const struct lt_ops *ops,const struct lq_producer *p,uint8_t *before,uint8_t *after,uint8_t *expected)
{
 memset(c,0,sizeof(*c));lp_init(&c->gpu,ops);c->producer=*p;c->source.fd=-1;
 c->before=before;c->after=after;c->expected=expected;
}
static int tick(struct lp_context *g,uint64_t *out,uint64_t *previous)
{
 uint64_t now=0;int e=g->ops.now_ns(g->ops.user,&now);if(e)return e;
 if(!now || now<*previous)return -EPROTO;
 *previous=now;*out=now;return 0;
}
static int retire(struct lq_context *c,struct lq_frame *f)
{
 struct lp_context *g=&c->gpu;int e,error=0;
 /* Called only before submit or after known successful fence. No retry of a
  * close that reports an error; stop the series and close its namespace later. */
 if(g->state==LT_QUARANTINED || g->state==LT_ATTEMPTED || g->state==LT_INFLIGHT)return -EBUSY;
 if(g->fence_fd>=0){int fd=g->fence_fd;g->fence_fd=-1;e=g->ops.close_fd(g->ops.user,fd);if(e)error=e;}
 if(g->bo[1].handle){struct drm_gem_close a={g->bo[1].handle,0};g->bo[1].handle=0;
  e=request(g,DRM_IOCTL_GEM_CLOSE,&a);if(e && !error)error=e;}
 if(c->acquired){c->acquired=0;e=c->producer.release(c->producer.user);if(e && !error)error=e;}
 if(f && error && !f->cleanup_error)f->cleanup_error=error;
 return error;
}
static int separate(const uint8_t *a,size_t an,const uint8_t *b,size_t bn)
{
 uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
 return a && b && x<=UINTPTR_MAX-an && y<=UINTPTR_MAX-bn && (x+an<=y || y+bn<=x);
}
int lq_run(struct lq_context *c,struct lq_result *r)
{
 struct lp_context *g;uint64_t previous=0,deadline=0,series_deadline=0;
 struct drm_etnaviv_gem_new alloc={LP_BO_BYTES,ETNA_BO_CACHED|ETNA_BO_FORCE_MMU,0};
 struct drm_etnaviv_gem_info map_info={0};int e=0,finish_error=0;
 if(!c || !r)return -EINVAL;
 g=&c->gpu;
 if(c->used || g->state!=LT_NEW || g->cleanup_called)return -EALREADY;
 c->used=1;memset(r,0,sizeof(*r));
 if(!c->producer.acquire || !c->producer.snapshot || !c->producer.release || !c->producer.finish ||
    !g->ops.open_render || !g->ops.close_fd || !g->ops.request || !g->ops.map || !g->ops.unmap ||
    !g->ops.now_ns || !g->ops.wait_fd || !separate(c->before,LD_PACKED_BYTES,c->after,LD_PACKED_BYTES) ||
    !separate(c->before,LD_PACKED_BYTES,c->expected,LP_BO_BYTES) || !separate(c->after,LD_PACKED_BYTES,c->expected,LP_BO_BYTES)){
    r->error=-EINVAL;r->state=LT_FAILED;return -EINVAL;}
 e=tick(g,&r->start,&previous);if(e)goto done;
 if(previous>UINT64_MAX-30000000000ull){e=-EOVERFLOW;goto done;}
 series_deadline=previous+30000000000ull;
 g->fd=g->ops.open_render(g->ops.user,"/dev/dri/renderD128");if(g->fd<0){e=g->fd;g->fd=-1;goto done;}
 g->state=LT_OPEN;e=identify(g,&r->identity);if(e)goto done;
 e=request(g,DRM_IOCTL_ETNAVIV_GEM_NEW,&alloc);if(e)goto done;
 if(!alloc.handle){e=-EPROTO;goto done;}g->bo[0].handle=alloc.handle;++r->allocated;
 map_info.handle=alloc.handle;e=request(g,DRM_IOCTL_ETNAVIV_GEM_INFO,&map_info);if(e)goto done;
 if(map_info.offset%4096u || map_info.offset>(uint64_t)INT64_MAX-LP_BO_BYTES){e=-EINVAL;goto done;}
 e=g->ops.map(g->ops.user,g->fd,map_info.offset,LP_BO_BYTES,&g->bo[0].map);if(e)goto done;
 if(!g->bo[0].map){e=-EFAULT;goto done;}++r->mapped;
 e=tick(g,&deadline,&previous);if(e)goto done;
 if(deadline>UINT64_MAX-5000000000ull){e=-EOVERFLOW;goto done;}
 e=prep(g,alloc.handle,ETNA_PREP_WRITE,deadline+5000000000ull);if(e)goto done;
 memset(g->bo[0].map,0xa5,LP_BO_BYTES);e=fini(g,alloc.handle);if(e)goto done;
 g->state=LT_ALLOCATED;
 for(uint32_t i=0;i<LS_COUNT;++i){
  struct lq_frame *f=&r->frames[i];struct drm_prime_handle prime={0};struct drm_etnaviv_gem_submit submit={0};
  struct sync_file_info fence={0};unsigned j;
  ++r->attempted;f->index=i;f->checked=(i==0u || i==LS_COUNT-1u);f->stage=1;
  e=tick(g,&f->acquire_start,&previous);if(e)goto frame_error;
  if(previous>=series_deadline){e=-ETIMEDOUT;goto frame_error;}
  c->acquired=1;e=c->producer.acquire(c->producer.user,i,&c->source,&f->pts,&f->generation);f->source=c->source;
  if(e)goto frame_error;
  f->stage=2;
  e=tick(g,&f->acquired,&previous);if(e)goto frame_error;
  if(previous>=series_deadline){e=-ETIMEDOUT;goto frame_error;}
  if(f->pts!=ls_predictions[i].pts || f->generation!=(uint64_t)i+1u){e=-ESTALE;goto frame_error;}
  e=ld_validate(&c->source);if(e)goto frame_error;
  if(f->checked){
   e=c->producer.snapshot(c->producer.user,&c->source,c->before,LD_PACKED_BYTES);if(e)goto frame_error;
   f->source_crc=crc(c->before,LD_PACKED_BYTES);
   if(f->source_crc!=ls_predictions[i].source_crc){e=-EBADMSG;goto frame_error;}
   e=ld_reference(c->before,LD_PACKED_BYTES,c->expected,LP_BO_BYTES);if(e)goto frame_error;
  }
  f->stage=3;prime.fd=c->source.fd;e=request(g,DRM_IOCTL_PRIME_FD_TO_HANDLE,&prime);if(e)goto frame_error;
  if(!prime.handle || prime.handle==alloc.handle){e=-EPROTO;goto frame_error;}
  g->bo[1].handle=prime.handle;++r->imports;
  e=ld_build(&c->source,prime.handle,alloc.handle,&c->packet);if(e)goto frame_error;
  if(c->packet.record.word_count!=1774u || c->packet.nr_relocs!=3u || c->packet.nr_bos!=2u){e=-EPROTO;goto frame_error;}
  f->stage=4;e=tick(g,&f->ready,&previous);if(e)goto frame_error;
  if(previous>=series_deadline){e=-ETIMEDOUT;goto frame_error;}
  submit.pipe=r->identity.core;submit.exec_state=ETNA_PIPE_2D;submit.nr_bos=c->packet.nr_bos;
  submit.nr_relocs=c->packet.nr_relocs;submit.stream_size=c->packet.record.word_count*4u;
  submit.bos=(uint64_t)(uintptr_t)c->packet.bos;submit.relocs=(uint64_t)(uintptr_t)c->packet.relocs;
  submit.stream=(uint64_t)(uintptr_t)c->packet.record.words;submit.flags=ETNA_SUBMIT_FENCE_FD_OUT;submit.fence_fd=-1;
  e=tick(g,&f->submitted,&previous);if(e)goto frame_error;
  if(previous>=series_deadline || previous>UINT64_MAX-500000000ull){e=-ETIMEDOUT;goto frame_error;}
  deadline=previous+500000000ull;
  f->stage=5;g->state=LT_ATTEMPTED;e=request(g,DRM_IOCTL_ETNAVIV_GEM_SUBMIT,&submit);if(e)goto uncertain;
  if(submit.fence_fd<0 || submit.fence_fd==g->fd || submit.fence_fd==c->source.fd){e=-EPROTO;goto uncertain;}
  g->fence_fd=submit.fence_fd;g->state=LT_INFLIGHT;
  e=tick(g,&f->submit_return,&previous);if(e)goto uncertain;
  f->stage=6;e=g->ops.wait_fd(g->ops.user,g->fence_fd,deadline);if(e)goto uncertain;
  e=g->ops.request(g->ops.user,g->fence_fd,SYNC_IOC_FILE_INFO,&fence);if(e)goto uncertain;
  f->fence_checked=1;f->fence_status=fence.status;
  if(fence.status!=1){e=-EIO;goto uncertain;}
  g->state=LT_COMPLETED;++r->completed;
  f->stage=7;e=tick(g,&f->completed,&previous);if(e)goto frame_error;
  if(f->checked){
   if(previous>UINT64_MAX-5000000000ull){e=-EOVERFLOW;goto frame_error;}
   e=prep(g,alloc.handle,ETNA_PREP_READ,previous+5000000000ull);if(e)goto frame_error;
   f->target_crc=crc(g->bo[0].map,LP_BO_BYTES);
   for(uint32_t at=0;at<LP_BO_BYTES;++at)if(((const uint8_t *)g->bo[0].map)[at]!=c->expected[at]){
    ++f->mismatches;if(lp_guard(0,at))++f->guard_mismatches;}
   e=fini(g,alloc.handle);if(e)goto frame_error;
   e=c->producer.snapshot(c->producer.user,&c->source,c->after,LD_PACKED_BYTES);if(e)goto frame_error;
   f->source_unchanged=!memcmp(c->before,c->after,LD_PACKED_BYTES);
   f->pixel_match=!f->mismatches && f->source_unchanged && f->target_crc==ls_predictions[i].target_crc;
   if(!f->pixel_match){e=-EBADMSG;goto frame_error;}
   ++r->diagnostic_frames;r->bytes_compared+=11408896u;
  }
  f->stage=8;e=retire(c,f);if(e){r->cleanup_error=e;goto frame_error;}++r->releases;
  e=tick(g,&f->retired,&previous);if(e)goto frame_error;
  ++r->retired;
  for(j=0;j<i;++j)if(r->frames[j].source.storage_device==f->source.storage_device && r->frames[j].source.storage_inode==f->source.storage_inode)break;
  if(j<i)++r->reused;else ++r->unique;
  if(previous>=series_deadline){e=-ETIMEDOUT;goto frame_error;}
  g->state=LT_ALLOCATED;continue;
uncertain:
  f->error=e;g->state=LT_QUARANTINED;r->state=g->state;r->error=e;return e;
frame_error:
  f->error=e;goto done;
 }
 if(!r->reused)e=-ENODATA;
done:
 if(g->state==LT_ATTEMPTED || g->state==LT_INFLIGHT || g->state==LT_QUARANTINED){
  g->state=LT_QUARANTINED;r->state=g->state;r->error=e?e:-EPROTO;return r->error;}
 r->error=e;
 /* Known-complete clocks/diagnostics/cleanup failures do not authorize another
  * job. They do allow namespace/producer cleanup, unlike uncertain execution. */
 {int cleanup=retire(c,r->attempted?&r->frames[r->attempted-1u]:NULL);
  if(cleanup && !r->cleanup_error)r->cleanup_error=cleanup;}
 {int cleanup=lp_cleanup(g);if(cleanup && !r->cleanup_error)r->cleanup_error=cleanup;}
 r->finish_called=1;finish_error=c->producer.finish(c->producer.user,r->retired==LS_COUNT);
 if(finish_error && !r->cleanup_error)r->cleanup_error=finish_error;
 if(!e && r->cleanup_error)e=r->cleanup_error;
 if(!e){e=tick(g,&r->end,&previous);if(!e && previous>=series_deadline)e=-ETIMEDOUT;}
 r->error=e;g->state=e?LT_FAILED:LT_RETIRED;r->state=g->state;return e;
}
