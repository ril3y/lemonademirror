/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include "mxsfb.h"
#include "linux/dma-buf.h"
#include "linux/sync_file.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <string.h>
_Static_assert(LM_LOGICAL_BYTES==8302080u,"DRM logical dumb size");
_Static_assert(LM_TARGET_BYTES==8302592u,"DMA object page-rounded size");
_Static_assert(LM_TARGET_BYTES>64u+LP_IMAGE_BYTES,"target active bounds");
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

void lm_init(struct lm_context *c,const struct lt_ops *gpu,const struct lm_owner_ops *owner)
{memset(c,0,sizeof(*c));lp_init(&c->gpu,gpu);c->owner=*owner;c->owner_fd=-1;c->export_fd=-1;}
int lm_cleanup(struct lm_context *c)
{
 int e,error;struct lp_context *g=&c->gpu;
 if(g->state==LT_QUARANTINED || g->state==LT_ATTEMPTED || g->state==LT_INFLIGHT)return -EBUSY;
 error=lp_cleanup(g);
 if(c->owner_map){void *map=c->owner_map;c->owner_map=NULL;
  e=c->owner.unmap(c->owner.user,map,LM_TARGET_BYTES);if(e && !error)error=e;}
 if(c->export_fd>=0){int fd=c->export_fd;c->export_fd=-1;e=c->owner.close(c->owner.user,fd);if(e && !error)error=e;}
 if(c->owner_handle && c->owner_fd>=0){struct drm_mode_destroy_dumb a={c->owner_handle};c->owner_handle=0;
  e=c->owner.request(c->owner.user,c->owner_fd,DRM_IOCTL_MODE_DESTROY_DUMB,&a);if(e && !error)error=e;}
 if(c->owner_fd>=0){int fd=c->owner_fd;c->owner_fd=-1;e=c->owner.close(c->owner.user,fd);if(e && !error)error=e;}
 return error;
}
static int owner_request(struct lm_context *c,unsigned long op,void *arg)
{return c->owner.request(c->owner.user,c->owner_fd,op,arg);}
static void compare(const volatile uint8_t *data,unsigned role,uint32_t bytes,struct lp_view *v)
{
 uint32_t table[256],crc=UINT32_MAX;
 for(unsigned i=0;i<256;++i){uint32_t n=i;for(unsigned j=0;j<8;++j)n=(n>>1)^((n&1u)?0xedb88320u:0u);table[i]=n;}
 for(uint32_t at=0;at<bytes;++at){uint8_t actual=data[at],expected=lp_byte(role,at);
  crc=(crc>>8)^table[(crc^actual)&255u];
  if(actual!=expected){++v->mismatches;if(lp_guard(role,at))++v->guard_mismatches;
   if(v->sample_count<LP_SAMPLES)v->samples[v->sample_count++]=(struct lp_sample){at,expected,actual};}}
 v->crc32=~crc;v->bytes=bytes;v->match=!v->mismatches;
}
int lm_execute(struct lm_context *c,struct lm_result *r)
{
 struct lp_context *g;struct drm_get_cap cap={DRM_CAP_DUMB_BUFFER,0};struct drm_version version={0};char name[32]={0};
 struct drm_prime_handle exported={0},imported={0};struct drm_mode_map_dumb owner_map={0};
 struct drm_etnaviv_gem_new source={LP_BO_BYTES,ETNA_BO_CACHED|ETNA_BO_FORCE_MMU,0};struct drm_etnaviv_gem_info source_map={0};
 struct le2d_frame frame;struct lt_binding bindings[2];struct lt_packet packet;struct drm_etnaviv_gem_submit submit={0};
 struct sync_file_info fence={0};uint64_t now=0,deadline=0;int e=0,completed=0;
 if(!c || !r)return -EINVAL;
 g=&c->gpu;if(c->used || g->state!=LT_NEW || g->cleanup_called)return -EALREADY;
 c->used=1;memset(r,0,sizeof(*r));
 if(!g->ops.open_render || !g->ops.request || !g->ops.map || !g->ops.unmap || !g->ops.close_fd || !g->ops.now_ns || !g->ops.wait_fd ||
  !c->owner.open || !c->owner.request || !c->owner.map || !c->owner.unmap || !c->owner.close || !c->owner.extent || !c->owner.sync || !c->owner.barrier){r->error=-EINVAL;r->state=LT_FAILED;return -EINVAL;}
 r->stage=1;g->fd=g->ops.open_render(g->ops.user,"/dev/dri/renderD128");if(g->fd<0){e=g->fd;g->fd=-1;goto done;}g->state=LT_OPEN;
 r->stage=2;e=identify(g,&r->identity);if(e)goto done;
 r->stage=3;c->owner_fd=c->owner.open(c->owner.user,"/dev/dri/card1");if(c->owner_fd<0){e=c->owner_fd;c->owner_fd=-1;goto done;}
 r->stage=4;version.name=name;version.name_len=sizeof(name);e=owner_request(c,DRM_IOCTL_VERSION,&version);if(e)goto done;
 if(version.name_len!=9 || memcmp(name,"mxsfb-drm",9)){e=-ENODEV;goto done;}
 r->stage=5;e=owner_request(c,DRM_IOCTL_GET_CAP,&cap);if(e)goto done;if(cap.value!=1){e=-ENOTSUP;goto done;}
 r->stage=6;r->allocation=(struct drm_mode_create_dumb){.width=1920,.height=1081,.bpp=32};
 e=owner_request(c,DRM_IOCTL_MODE_CREATE_DUMB,&r->allocation);if(e)goto done;
 /* Retain a returned handle before checking any other fields, so a rejected
  * allocation still gets private-owner cleanup. Logical size is NOT GEM size. */
 c->owner_handle=r->allocation.handle;if(c->owner_handle)++r->owner_allocations;
 if(!c->owner_handle || r->allocation.width!=1920 || r->allocation.height!=1081 || r->allocation.bpp!=32 ||
    r->allocation.pitch!=7680 || r->allocation.size!=LM_LOGICAL_BYTES || r->allocation.flags){e=-ENOTSUP;goto done;}
 r->stage=7;exported.handle=c->owner_handle;exported.flags=DRM_CLOEXEC|DRM_RDWR;exported.fd=-1;
 e=owner_request(c,DRM_IOCTL_PRIME_HANDLE_TO_FD,&exported);if(e)goto done;
 if(exported.fd<0 || exported.fd==c->owner_fd || exported.fd==g->fd){e=-EPROTO;goto done;}
 c->export_fd=exported.fd;++r->prime_exports;
 r->stage=8;e=c->owner.extent(c->owner.user,c->export_fd,&r->fd_bytes,&r->storage_device,&r->storage_inode);if(e)goto done;
 if(r->fd_bytes!=LM_TARGET_BYTES || !r->storage_inode){e=-ENOTSUP;goto done;}
 r->stage=9;owner_map.handle=c->owner_handle;e=owner_request(c,DRM_IOCTL_MODE_MAP_DUMB,&owner_map);if(e)goto done;
 if(owner_map.offset%4096u || owner_map.offset>(uint64_t)INT64_MAX-LM_TARGET_BYTES){e=-EINVAL;goto done;}
 e=c->owner.map(c->owner.user,c->owner_fd,owner_map.offset,LM_TARGET_BYTES,&c->owner_map);if(e)goto done;
 if(!c->owner_map){e=-EFAULT;goto done;}++r->owner_mappings;
 r->stage=10;e=c->owner.sync(c->owner.user,c->export_fd,DMA_BUF_SYNC_START|DMA_BUF_SYNC_WRITE);if(e)goto done;++r->write_start;
 memset(c->owner_map,0xa5,LM_TARGET_BYTES);c->owner.barrier(c->owner.user);
 r->stage=11;e=c->owner.sync(c->owner.user,c->export_fd,DMA_BUF_SYNC_END|DMA_BUF_SYNC_WRITE);if(e)goto done;++r->write_end;
 r->stage=12;e=request(g,DRM_IOCTL_ETNAVIV_GEM_NEW,&source);if(e)goto done;
 if(!source.handle){e=-EPROTO;goto done;}g->bo[1].handle=source.handle;++r->source_allocations;
 r->stage=13;source_map.handle=source.handle;e=request(g,DRM_IOCTL_ETNAVIV_GEM_INFO,&source_map);if(e)goto done;
 if(source_map.offset%4096u || source_map.offset>(uint64_t)INT64_MAX-LP_BO_BYTES){e=-EINVAL;goto done;}
 r->stage=14;e=g->ops.map(g->ops.user,g->fd,source_map.offset,LP_BO_BYTES,&g->bo[1].map);if(e)goto done;
 if(!g->bo[1].map){e=-EFAULT;goto done;}++r->source_mappings;
 r->stage=15;e=g->ops.now_ns(g->ops.user,&now);if(e)goto done;
 if(now>UINT64_MAX-5000000000ull){e=-EOVERFLOW;goto done;}deadline=now+5000000000ull;
 e=prep(g,source.handle,ETNA_PREP_WRITE,deadline);if(e)goto done;
 for(uint32_t at=0;at<LP_BO_BYTES;++at)((uint8_t *)g->bo[1].map)[at]=lp_byte(1,at);
 r->stage=16;e=fini(g,source.handle);if(e)goto done;
 r->stage=17;imported.fd=c->export_fd;e=request(g,DRM_IOCTL_PRIME_FD_TO_HANDLE,&imported);if(e)goto done;
 if(!imported.handle || imported.handle==source.handle){e=-EPROTO;goto done;}g->bo[0].handle=imported.handle;++r->prime_imports;
 /* Foreign destination is never GEM_NEW'd or mapped in etnaviv, and never
  * uses its imported-WC handle with ETNAVIV CPU_PREP/FINI. */
 r->stage=18;lp_frame(&frame);bindings[0]=(struct lt_binding){1,1,LP_BO_BYTES,imported.handle};
 bindings[1]=(struct lt_binding){2,1,LP_BO_BYTES,source.handle};e=lp_build(&frame,bindings,2,&packet);if(e)goto done;
 r->packet_words=packet.record.word_count;r->bands=LP_BANDS;g->state=LT_PREPARED;
 submit.pipe=r->identity.core;submit.exec_state=ETNA_PIPE_2D;submit.nr_bos=packet.nr_bos;submit.nr_relocs=packet.nr_relocs;
 submit.stream_size=packet.record.word_count*4u;submit.bos=(uint64_t)(uintptr_t)packet.bos;
 submit.relocs=(uint64_t)(uintptr_t)packet.relocs;submit.stream=(uint64_t)(uintptr_t)packet.record.words;
 submit.flags=ETNA_SUBMIT_FENCE_FD_OUT;submit.fence_fd=-1;
 r->stage=19;g->state=LT_ATTEMPTED;r->submit_attempts=1;e=request(g,DRM_IOCTL_ETNAVIV_GEM_SUBMIT,&submit);if(e)goto uncertain;
 if(submit.fence_fd<0 || submit.fence_fd==g->fd || submit.fence_fd==c->owner_fd || submit.fence_fd==c->export_fd){e=-EPROTO;goto uncertain;}
 g->fence_fd=submit.fence_fd;g->state=LT_INFLIGHT;
 r->stage=20;e=g->ops.now_ns(g->ops.user,&now);if(e)goto uncertain;
 if(now>UINT64_MAX-500000000ull){e=-EOVERFLOW;goto uncertain;}
 r->stage=21;e=g->ops.wait_fd(g->ops.user,g->fence_fd,now+500000000ull);if(e)goto uncertain;
 r->stage=22;e=g->ops.request(g->ops.user,g->fence_fd,SYNC_IOC_FILE_INFO,&fence);if(e)goto uncertain;
 r->fence_checked=1;r->fence_status=fence.status;if(fence.status!=1){e=-EIO;goto uncertain;}
 g->state=LT_COMPLETED;completed=1;
 r->stage=23;e=c->owner.sync(c->owner.user,c->export_fd,DMA_BUF_SYNC_START|DMA_BUF_SYNC_READ);if(e)goto done;++r->read_start;
 c->owner.barrier(c->owner.user);compare(c->owner_map,0,LM_TARGET_BYTES,&r->view[0]);c->owner.barrier(c->owner.user);
 r->stage=24;e=c->owner.sync(c->owner.user,c->export_fd,DMA_BUF_SYNC_END|DMA_BUF_SYNC_READ);if(e)goto done;++r->read_end;
 e=g->ops.now_ns(g->ops.user,&now);if(e)goto done;
 if(now>UINT64_MAX-5000000000ull){e=-EOVERFLOW;goto done;}
 e=prep(g,source.handle,ETNA_PREP_READ,now+5000000000ull);if(e)goto done;
 compare(g->bo[1].map,1,LP_BO_BYTES,&r->view[1]);r->stage=25;e=fini(g,source.handle);r->view[1].fini_error=e;if(e)goto done;
 r->bytes_compared=LM_TARGET_BYTES+LP_BO_BYTES;r->pixel_match=r->view[0].match && r->view[1].match;
 if(!r->pixel_match)e=-EBADMSG;
 goto done;
uncertain:
 g->state=LT_QUARANTINED;r->state=g->state;r->error=e;return e;
done:
 r->error=e;r->cleanup_error=lm_cleanup(c);if(!e && r->cleanup_error)e=r->cleanup_error;
 r->error=e;g->state=(!e && completed)?LT_RETIRED:LT_FAILED;r->state=g->state;if(!e)r->stage=26;return e;
}
