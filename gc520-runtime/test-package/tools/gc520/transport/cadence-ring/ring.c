/* SPDX-License-Identifier: MIT */
#include "ring.h"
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

static int failure(struct vc_context *c,int error)
{c->failed=1;if(!c->error)c->error=error;return error;}
static int tick(struct vc_context *c,struct lp_context *g,uint64_t *out)
{int e=g->ops.now_ns(g->ops.user,out);if(e)return e;if(!*out || *out<c->last_ns)return -EPROTO;c->last_ns=*out;return 0;}
static int uncertain(struct vc_context *c,struct lp_context *g,int e)
{c->quarantined=1;g->state=LT_QUARANTINED;return failure(c,e);}
void vc_init(struct vc_context *c,const struct lt_ops *gpu,const struct lm_owner_ops owner[VC_SLOTS],
 const struct vc_producer *p,const struct vc_prediction predictions[VC_CORPUS],uint8_t *before,uint8_t *after,uint8_t *expected,uint8_t *target_readback)
{
 memset(c,0,sizeof(*c));for(unsigned i=0;i<VC_SLOTS;++i)lm_init(&c->slots[i].owner,gpu,&owner[i]);
 c->render_fd=-1;c->producer=*p;c->predictions=predictions;c->source.fd=-1;c->before=before;c->after=after;c->expected=expected;c->target_readback=target_readback;
}
int vc_setup(struct vc_context *c)
{
 if(!c || c->used || c->cleanup_called)return -EALREADY;
 c->used=1;
 if(!c->producer.acquire || !c->producer.snapshot || !c->producer.release || !c->producer.finish || !c->predictions ||
 !separate(c->before,LD_PACKED_BYTES,c->after,LD_PACKED_BYTES) || !separate(c->before,LD_PACKED_BYTES,c->expected,LM_TARGET_BYTES) ||
 !separate(c->after,LD_PACKED_BYTES,c->expected,LM_TARGET_BYTES) ||
 !separate(c->target_readback,LM_TARGET_BYTES,c->before,LD_PACKED_BYTES) ||
 !separate(c->target_readback,LM_TARGET_BYTES,c->after,LD_PACKED_BYTES) ||
 !separate(c->target_readback,LM_TARGET_BYTES,c->expected,LM_TARGET_BYTES))return failure(c,-EINVAL);
 for(unsigned i=0;i<VC_SLOTS;++i){struct vc_slot *s=&c->slots[i];struct lp_context *g=&s->owner.gpu;struct drm_prime_handle imported={0};int e;
  if(!g->ops.open_render || !g->ops.close_fd || !g->ops.request || !g->ops.now_ns || !g->ops.wait_fd || !g->ops.unmap ||
   !s->owner.owner.open || !s->owner.owner.request || !s->owner.owner.map || !s->owner.owner.unmap || !s->owner.owner.close ||
   !s->owner.owner.extent || !s->owner.owner.sync || !s->owner.owner.barrier)return failure(c,-EINVAL);
  if(!i){g->fd=g->ops.open_render(g->ops.user,"/dev/dri/renderD128");if(g->fd<0){e=g->fd;g->fd=-1;return failure(c,e);}
   c->render_fd=g->fd;++c->render_opens;e=identify(g,&s->result.identity);if(e)return failure(c,e);
  }else {g->fd=c->render_fd;s->result.identity=c->slots[0].result.identity;}
  g->state=LT_OPEN;
  e=lx_owner_prepare(&s->owner,&s->result);if(e)return failure(c,e);
  if(i && s->result.storage_device==c->slots[0].result.storage_device && s->result.storage_inode==c->slots[0].result.storage_inode)return failure(c,-ESTALE);
  imported.fd=s->owner.export_fd;e=request(g,DRM_IOCTL_PRIME_FD_TO_HANDLE,&imported);if(e)return failure(c,e);
  if(!imported.handle)return failure(c,-EPROTO);
  g->bo[0].handle=imported.handle;++s->result.prime_imports;g->state=LT_ALLOCATED;
 }
 for(unsigned i=0;i<VC_SLOTS;++i){const uint8_t *map=c->slots[i].owner.owner_map;
  if(!separate(map,LM_TARGET_BYTES,c->target_readback,LM_TARGET_BYTES) || !separate(map,LM_TARGET_BYTES,c->expected,LM_TARGET_BYTES) || !separate(map,LM_TARGET_BYTES,c->before,LD_PACKED_BYTES) || !separate(map,LM_TARGET_BYTES,c->after,LD_PACKED_BYTES))return failure(c,-EINVAL);
 }
 if(!separate(c->slots[0].owner.owner_map,LM_TARGET_BYTES,c->slots[1].owner.owner_map,LM_TARGET_BYTES))return failure(c,-EINVAL);
 c->setup_complete=1;return 0;
}
static int live_fd(const struct vc_context *c,int fd)
{
 for(unsigned i=0;i<VC_SLOTS;++i)if(fd==c->slots[i].owner.gpu.fd || fd==c->slots[i].owner.owner_fd || fd==c->slots[i].owner.export_fd)return 1;
 return 0;
}
int vc_prefetch(struct vc_context *c,uint32_t slot,uint32_t index)
{
 struct vc_slot *s;struct lp_context *g;struct vc_frame *f;struct drm_prime_handle imported={0};uint64_t pts=0,generation=0;int e;
 if(!c || !c->setup_complete || c->failed || c->cleanup_called || c->pending || c->acquire_attempted ||
   slot>=VC_SLOTS || index>=VC_COUNT || index!=c->next_index || slot!=index%VC_SLOTS)return -EINVAL;
 s=&c->slots[slot];g=&s->owner.gpu;f=&c->frames[index];
 if(s->phase!=VC_FREE && s->phase!=VC_CONSUMER)return failure(c,-EBUSY);
 if(g->bo[1].handle || g->fence_fd>=0 || g->state!=LT_ALLOCATED)return failure(c,-EBUSY);
 c->pending=1;c->pending_index=index;c->pending_slot=slot;f->index=index;f->slot=slot;f->stage=1;
 {uint64_t stamp;e=tick(c,g,&stamp);if(e)return failure(c,e);if(!f->acquire_begin_ns)f->acquire_begin_ns=stamp;}
 if(f->acquire_attempts==UINT32_MAX)return failure(c,-EOVERFLOW);
 ++f->acquire_attempts;f->diagnostic=(index==0u || index==VC_COUNT-1u);c->source.fd=-1;
 c->acquire_attempted=1;e=c->producer.acquire(c->producer.user,index,&c->source,&pts,&generation);f->source=c->source;
 f->pts=pts;f->generation=generation;
 /* EAGAIN is legal only before acquiring any source lease or fd. The
  * producer adapter must guarantee that contract; no release/retry of a job. */
 if(e==-EAGAIN){if(c->source.fd!=-1)return failure(c,-EPROTO);c->pending=0;c->acquire_attempted=0;return e;}
 if(e)return failure(c,e);
 if(pts!=(uint64_t)index*1000000000u/60u || generation!=(uint64_t)index+1u)return failure(c,-ESTALE);
 f->stage=2;e=ld_validate(&c->source);if(e)return failure(c,e);
 if(live_fd(c,c->source.fd))return failure(c,-EPROTO);
 for(unsigned j=0;j<VC_SLOTS;++j)if(c->source.storage_device==c->slots[j].result.storage_device && c->source.storage_inode==c->slots[j].result.storage_inode)return failure(c,-ESTALE);
 if(f->diagnostic){
 e=c->producer.snapshot(c->producer.user,&c->source,c->before,LD_PACKED_BYTES);if(e)return failure(c,e);
 f->source_crc=crc(c->before,LD_PACKED_BYTES);if(f->source_crc!=c->predictions[index%VC_CORPUS].source_crc)return failure(c,-EBADMSG);
 e=ld_reference(c->before,LD_PACKED_BYTES,c->expected,LP_BO_BYTES);if(e)return failure(c,e);
 memset(c->expected+LP_BO_BYTES,0xa5,LM_TARGET_BYTES-LP_BO_BYTES);
 }
 f->stage=3;imported.fd=c->source.fd;e=request(g,DRM_IOCTL_PRIME_FD_TO_HANDLE,&imported);if(e)return failure(c,e);
 if(!imported.handle || imported.handle==g->bo[0].handle)return failure(c,-EPROTO);
 g->bo[1].handle=imported.handle;++c->source_imports;
 e=ld_build(&c->source,imported.handle,g->bo[0].handle,&c->packet);if(e)return failure(c,e);
 if(c->packet.record.word_count!=1774 || c->packet.nr_bos!=2 || c->packet.nr_relocs!=3)return failure(c,-EPROTO);
 g->state=LT_PREPARED;f->stage=4;e=tick(c,g,&f->source_ready_ns);return e?failure(c,e):0;
}
static int source_retire(struct vc_context *c)
{
 struct lp_context *g;int e,error=0;if(!c->pending)return 0;g=&c->slots[c->pending_slot].owner.gpu;
 if(c->quarantined || g->state==LT_ATTEMPTED || g->state==LT_INFLIGHT || g->state==LT_QUARANTINED)return -EBUSY;
 if(g->fence_fd>=0){int fd=g->fence_fd;g->fence_fd=-1;e=g->ops.close_fd(g->ops.user,fd);if(e)error=e;}
 if(g->bo[1].handle){struct drm_gem_close close={g->bo[1].handle,0};g->bo[1].handle=0;e=request(g,DRM_IOCTL_GEM_CLOSE,&close);if(e && !error)error=e;}
 if(c->acquire_attempted){c->acquire_attempted=0;e=c->producer.release(c->producer.user);if(e && !error)error=e;++c->source_releases;}
 c->pending=0;g->state=LT_ALLOCATED;return error;
}
int vc_draw(struct vc_context *c,uint32_t slot)
{
 struct vc_slot *s;struct lp_context *g;struct vc_frame *f;struct drm_etnaviv_gem_submit submit={0};struct sync_file_info fence={0};uint64_t limit;int e;
 if(!c || c->failed || c->quarantined || !c->pending || slot!=c->pending_slot || slot>=VC_SLOTS)return -EINVAL;
 s=&c->slots[slot];g=&s->owner.gpu;f=&c->frames[c->pending_index];
 /* Metadata prefetch never grants access to a still-consumed destination. */
 if(s->phase!=VC_FREE)return -EBUSY;
 if(g->state!=LT_PREPARED || !g->bo[0].handle || !g->bo[1].handle)return failure(c,-EPROTO);
 submit.pipe=s->result.identity.core;submit.exec_state=ETNA_PIPE_2D;submit.nr_bos=c->packet.nr_bos;submit.nr_relocs=c->packet.nr_relocs;
 submit.stream_size=c->packet.record.word_count*4u;submit.bos=(uint64_t)(uintptr_t)c->packet.bos;
 submit.relocs=(uint64_t)(uintptr_t)c->packet.relocs;submit.stream=(uint64_t)(uintptr_t)c->packet.record.words;
 submit.flags=ETNA_SUBMIT_FENCE_FD_OUT;submit.fence_fd=-1;
 e=tick(c,g,&f->submit_ns);if(e)return failure(c,e);if(f->submit_ns>UINT64_MAX-500000000u)return failure(c,-EOVERFLOW);limit=f->submit_ns+500000000u;
 s->phase=VC_WRITING;g->state=LT_ATTEMPTED;++c->submissions;f->stage=5;e=request(g,DRM_IOCTL_ETNAVIV_GEM_SUBMIT,&submit);if(e)return uncertain(c,g,e);
 if(submit.fence_fd<0 || live_fd(c,submit.fence_fd) || submit.fence_fd==c->source.fd)return uncertain(c,g,-EPROTO);
 g->fence_fd=submit.fence_fd;g->state=LT_INFLIGHT;f->stage=6;e=g->ops.wait_fd(g->ops.user,g->fence_fd,limit);if(e)return uncertain(c,g,e);
 e=g->ops.request(g->ops.user,g->fence_fd,SYNC_IOC_FILE_INFO,&fence);if(e)return uncertain(c,g,e);
 f->fence_status=fence.status;if(fence.status!=1)return uncertain(c,g,-EIO);g->state=LT_COMPLETED;s->phase=VC_READY;
 e=tick(c,g,&f->fence_ns);if(e)return failure(c,e);
 /* Measured frames have NO CPU readback/reference/hash/snapshot.
  * This separate API always checks indices0/332 only; no CLI bypass flag. */
 if(f->diagnostic){
 /* The only owner-map read is a sequential full-length snapshot inside the
  * existing READ epoch. All CRC/byte/guard checks then read ordinary heap RAM.
  * No DMA/GPU allocation, new command, or weakening of the oracle is involved. */
 e=tick(c,g,&f->owner_read_begin_ns);if(e)return failure(c,e);
 f->stage=7;e=s->owner.owner.sync(s->owner.owner.user,s->owner.export_fd,DMA_BUF_SYNC_START|DMA_BUF_SYNC_READ);if(e)return failure(c,e);++s->result.read_start;
 s->owner.owner.barrier(s->owner.owner.user);
 memcpy(c->target_readback,s->owner.owner_map,LM_TARGET_BYTES);
 s->owner.owner.barrier(s->owner.owner.user);e=s->owner.owner.sync(s->owner.owner.user,s->owner.export_fd,DMA_BUF_SYNC_END|DMA_BUF_SYNC_READ);if(e)return failure(c,e);++s->result.read_end;
 e=tick(c,g,&f->owner_read_end_ns);if(e)return failure(c,e);
 f->target_crc=crc(c->target_readback,LM_TARGET_BYTES);
 for(uint32_t at=0;at<LM_TARGET_BYTES;++at)if(c->target_readback[at]!=c->expected[at]){++f->mismatches;if(at<64u || at>=64u+LP_IMAGE_BYTES)++f->guard_mismatches;}
 e=tick(c,g,&f->compare_end_ns);if(e)return failure(c,e);
 e=c->producer.snapshot(c->producer.user,&c->source,c->after,LD_PACKED_BYTES);if(e)return failure(c,e);
 e=tick(c,g,&f->source_snapshot_end_ns);if(e)return failure(c,e);
 f->source_unchanged=!memcmp(c->before,c->after,LD_PACKED_BYTES);f->pixel_match=!f->mismatches && f->source_unchanged && f->target_crc==c->predictions[f->index%VC_CORPUS].target_crc;
 if(!f->pixel_match)return failure(c,-EBADMSG);
 }
 f->stage=8;e=source_retire(c);if(e)return failure(c,e);e=tick(c,g,&f->source_retired_ns);if(e)return failure(c,e);f->stage=9;return 0;
}
int vc_commit(struct vc_context *c,uint32_t slot)
{
 struct vc_slot *s;if(!c || c->failed || c->pending || c->cleanup_called || slot>=VC_SLOTS || c->next_index>=VC_COUNT || slot!=c->next_index%VC_SLOTS)return -EINVAL;
 s=&c->slots[slot];if(s->phase!=VC_READY)return -EBUSY;
 s->phase=VC_CONSUMER;s->generation=c->next_index+1u;++s->commits;++c->next_index;return 0;
}
int vc_release(struct vc_context *c,uint32_t slot,uint32_t generation)
{
 struct vc_slot *s;if(!c || c->quarantined || c->cleanup_called || slot>=VC_SLOTS)return -EINVAL;
 s=&c->slots[slot];if(s->phase!=VC_CONSUMER || s->generation!=generation || s->releases+1u!=s->commits)return failure(c,-EPROTO);
 ++s->releases;s->phase=VC_FREE;return 0;
}
int vc_cleanup(struct vc_context *c)
{
 int error=0,e;if(!c || c->cleanup_called)return -EALREADY;
 if(c->quarantined)return -EBUSY;
 for(unsigned i=0;i<VC_SLOTS;++i)if(c->slots[i].phase==VC_CONSUMER || c->slots[i].owner.gpu.state==LT_ATTEMPTED || c->slots[i].owner.gpu.state==LT_INFLIGHT || c->slots[i].owner.gpu.state==LT_QUARANTINED)return -EBUSY;
 c->cleanup_called=1;e=source_retire(c);if(e)error=e;
 /* Both target handles live in ONE DRM file. Drop every handle while that
  * namespace is open, then close its fd ONCE, before exporter-owner cleanup. */
 for(unsigned i=0;i<VC_SLOTS;++i){struct lp_context *g=&c->slots[i].owner.gpu;
  if(g->bo[0].handle){struct drm_gem_close close={g->bo[0].handle,0};g->bo[0].handle=0;e=request(g,DRM_IOCTL_GEM_CLOSE,&close);if(e && !error)error=e;}
 }
 if(c->render_fd>=0){int fd=c->render_fd;c->render_fd=-1;++c->render_close_calls;e=c->slots[0].owner.gpu.ops.close_fd(c->slots[0].owner.gpu.ops.user,fd);if(e && !error)error=e;}
 for(unsigned i=0;i<VC_SLOTS;++i)c->slots[i].owner.gpu.fd=-1;
 for(unsigned i=0;i<VC_SLOTS;++i){e=lm_cleanup(&c->slots[i].owner);if(e && !error)error=e;}
 if(c->setup_complete){c->finish_called=1;e=c->producer.finish(c->producer.user,c->next_index==VC_COUNT);if(e && !error)error=e;}
 if(error)failure(c,error);
 return error;
}
