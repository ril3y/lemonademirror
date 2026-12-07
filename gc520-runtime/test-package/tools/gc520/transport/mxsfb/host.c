/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include "mxsfb.h"
#include "linux/dma-buf.h"
#include "linux/sync_file.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../csc-panel/golden.h"
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"FAIL line%d %s\n",__LINE__,#x);return 1;}}while(0)
struct fake {
 unsigned calls,fail_at,hit,bad,submits,allocs,maps,owner_allocs,owner_maps,exports,imports,reads,writes,finis;
 unsigned closes,owner_closes,unmaps,owner_unmaps,destroys,write_start,write_end,read_start,read_end,barriers;
 int render_live,owner_live,export_live,owner_bo,source_live,target_import,fence_live,epoch,owner_epoch,completed;
 int customer,feature,owner_name,cap,bad_logical,bad_extent,bad_pitch,invalid_fence,status,corrupt,overflow;
 uint64_t now;uint8_t *data[2];
};
static int event(struct fake *f){++f->calls;if(f->calls==f->fail_at){f->hit=1;return -EIO;}return 0;}
static int bad(struct fake *f){++f->bad;return -EPROTO;}
static int open_render(void *u,const char *name){struct fake *f=u;if(event(f))return -EIO;
 if(strcmp(name,"/dev/dri/renderD128") || f->render_live)return bad(f);

 f->render_live=1;return 7;}
static int close_render(void *u,int fd){struct fake *f=u;if(event(f))return -EIO;
 if(fd==9 && f->fence_live && f->completed){f->fence_live=0;++f->closes;return 0;}
 if(fd==7 && f->render_live){f->render_live=f->source_live=f->target_import=0;++f->closes;return 0;}return bad(f);
 }
static int request(void *u,int fd,unsigned long op,void *arg)
{
 static const uint32_t words[]={0xe02c7eca,0xe9399eff,0xfe1fb2db,0xceff0080,0x10000005,0,0x20000,0,0,0,0,0,0};struct fake *f=u;
 if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_FINI){if(!f->epoch)return bad(f);
 f->epoch=0;++f->finis;}
 if(event(f))return -EIO;
 if(op==SYNC_IOC_FILE_INFO){struct sync_file_info *a=arg;if(fd!=9 || !f->fence_live)return bad(f);
 a->status=f->status;f->completed=a->status==1;return 0;}
 if(fd!=7 || !f->render_live)return bad(f);

 if(op==DRM_IOCTL_VERSION){struct drm_version *a=arg;memcpy(a->name,"etnaviv",7);a->name_len=7;return 0;}
 if(op==DRM_IOCTL_ETNAVIV_GET_PARAM){struct drm_etnaviv_param *a=arg;
  if(a->param==ETNAVIV_PARAM_GPU_MODEL){if(a->pipe==0){a->value=0x600;return 0;}if(a->pipe==2){a->value=0x520;return 0;}return -ENXIO;}
  if(a->pipe!=2)return bad(f);

  if(a->param==ETNAVIV_PARAM_GPU_REVISION)a->value=0x5341;
  else if(a->param==ETNAVIV_PARAM_GPU_PRODUCT_ID)a->value=0x5202;
  else if(a->param==ETNAVIV_PARAM_GPU_CUSTOMER_ID)a->value=f->customer?0x204u:0u;
  else if(a->param==ETNAVIV_PARAM_GPU_ECO_ID)a->value=0;
  else if(a->param>=ETNAVIV_PARAM_GPU_FEATURES_0 && a->param<ETNAVIV_PARAM_GPU_FEATURES_0+13u){unsigned i=a->param-ETNAVIV_PARAM_GPU_FEATURES_0;a->value=words[i];if(f->feature==(int)i+1)a->value^=1;}
  else return bad(f);
 return 0;}
 if(op==DRM_IOCTL_ETNAVIV_GEM_NEW){struct drm_etnaviv_gem_new *a=arg;
  if(f->allocs || a->size!=LP_BO_BYTES || a->flags!=(ETNA_BO_CACHED|ETNA_BO_FORCE_MMU) || a->handle)return bad(f);

  ++f->allocs;f->source_live=1;a->handle=12;return 0;}
 if(op==DRM_IOCTL_ETNAVIV_GEM_INFO){struct drm_etnaviv_gem_info *a=arg;if(a->handle!=12 || !f->source_live)return bad(f);
 a->offset=4096;return 0;}
 if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_PREP){struct drm_etnaviv_gem_cpu_prep *a=arg;
  if(a->handle!=12 || !f->source_live || f->epoch)return bad(f);

  if(a->op==ETNA_PREP_READ){if(!f->completed)return bad(f);
 ++f->reads;}
  else if(a->op==ETNA_PREP_WRITE){if(f->submits)return bad(f);
 ++f->writes;}else return bad(f);
 f->epoch=1;return 0;}
 if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_FINI)return 0;
 if(op==DRM_IOCTL_PRIME_FD_TO_HANDLE){struct drm_prime_handle *a=arg;
  if(a->fd!=40 || a->flags || a->handle || !f->export_live || !f->owner_bo || f->target_import || f->owner_epoch || !f->write_end)return bad(f);

  a->handle=11;f->target_import=1;++f->imports;return 0;}
 if(op==DRM_IOCTL_ETNAVIV_GEM_SUBMIT){struct drm_etnaviv_gem_submit *a=arg;
  const struct drm_etnaviv_gem_submit_bo *b=(void *)(uintptr_t)a->bos;
  const struct drm_etnaviv_gem_submit_reloc *rel=(void *)(uintptr_t)a->relocs;
  if(f->submits || !f->source_live || !f->target_import || !f->owner_bo || !f->owner_maps || f->epoch || f->owner_epoch ||
   a->pipe!=2 || a->exec_state!=ETNA_PIPE_2D || a->nr_bos!=2 || a->nr_relocs!=3 || a->flags!=ETNA_SUBMIT_FENCE_FD_OUT || a->fence_fd!=-1 ||
   a->fence || a->pmrs || a->nr_pmrs || a->stream_size!=sizeof(golden) || memcmp((void *)(uintptr_t)a->stream,golden,sizeof(golden)) ||
   b[0].handle!=12 || b[0].flags!=1 || b[0].presumed || b[1].handle!=11 || b[1].flags!=3 || b[1].presumed ||
   rel[0].submit_offset!=188 || rel[0].reloc_offset!=LP_Y_OFF || rel[0].reloc_idx || rel[0].flags ||
   rel[1].submit_offset!=196 || rel[1].reloc_offset!=64 || rel[1].reloc_idx!=1 || rel[1].flags ||
   rel[2].submit_offset!=204 || rel[2].reloc_offset!=LP_UV_OFF || rel[2].reloc_idx || rel[2].flags)return bad(f);

  ++f->submits;
  /* Policy/lifetime fake only: NOT independent GPU arithmetic evidence. */
  for(unsigned at=0;at<LM_TARGET_BYTES;++at)f->data[0][at]=lp_byte(0,at);
  if(f->corrupt==1)f->data[0][64]^=1;
  if(f->corrupt==2)f->data[0][LM_TARGET_BYTES-1u]^=1;
  if(f->corrupt==3)f->data[1][0]^=1;
  if(f->invalid_fence==1)a->fence_fd=-1;
  else if(f->invalid_fence==2)a->fence_fd=7;
  else if(f->invalid_fence==3)a->fence_fd=13;
  else if(f->invalid_fence==4)a->fence_fd=40;
  else {a->fence_fd=9;f->fence_live=1;}return 0;}
 if(op==DRM_IOCTL_GEM_CLOSE){struct drm_gem_close *a=arg;
  if(a->handle==11 && f->target_import){f->target_import=0;return 0;}
  if(a->handle==12 && f->source_live){f->source_live=0;return 0;}return bad(f);
 }
 return bad(f);

}
static int map_render(void *u,int fd,uint64_t offset,size_t bytes,void **out){struct fake *f=u;if(event(f))return -EIO;
 if(fd!=7 || offset!=4096 || bytes!=LP_BO_BYTES || f->maps || !f->source_live)return bad(f);

 ++f->maps;*out=f->data[1];return 0;}
static int unmap_render(void *u,void *map,size_t bytes){struct fake *f=u;if(event(f))return -EIO;
 if(map!=f->data[1] || bytes!=LP_BO_BYTES || f->unmaps || (f->submits && !f->completed))return bad(f);

 ++f->unmaps;return 0;}
static int now(void *u,uint64_t *value){struct fake *f=u;if(event(f))return -EIO;f->now+=1000000;*value=f->overflow?UINT64_MAX-1u:f->now;return 0;}
static int wait_fd(void *u,int fd,uint64_t deadline){struct fake *f=u;if(event(f))return -EIO;
 if(fd!=9 || !f->fence_live || deadline<=f->now)return bad(f);
 return 0;}
static int open_owner(void *u,const char *path){struct fake *f=u;if(event(f))return -EIO;
 if(strcmp(path,"/dev/dri/card1") || f->owner_live)return bad(f);
 f->owner_live=1;return 13;}
static int request_owner(void *u,int fd,unsigned long op,void *arg){struct fake *f=u;if(event(f))return -EIO;
 if(fd!=13 || !f->owner_live)return bad(f);

 if(op==DRM_IOCTL_VERSION){struct drm_version *a=arg;memcpy(a->name,f->owner_name?"etnaviv__":"mxsfb-drm",9);a->name_len=9;return 0;}
 if(op==DRM_IOCTL_GET_CAP){struct drm_get_cap *a=arg;if(a->capability!=DRM_CAP_DUMB_BUFFER)return bad(f);
 a->value=f->cap?0u:1u;return 0;}
 if(op==DRM_IOCTL_MODE_CREATE_DUMB){struct drm_mode_create_dumb *a=arg;
  if(a->width!=1920 || a->height!=1081 || a->bpp!=32 || a->handle || a->pitch || a->size || a->flags || f->owner_allocs)return bad(f);

  ++f->owner_allocs;f->owner_bo=1;a->handle=77;a->pitch=f->bad_pitch?7744u:7680u;a->size=f->bad_logical?LM_TARGET_BYTES:LM_LOGICAL_BYTES;return 0;}
 if(op==DRM_IOCTL_PRIME_HANDLE_TO_FD){struct drm_prime_handle *a=arg;
  if(a->handle!=77 || a->flags!=(DRM_CLOEXEC|DRM_RDWR) || a->fd!=-1 || !f->owner_bo || f->export_live)return bad(f);

  ++f->exports;f->export_live=1;a->fd=40;return 0;}
 if(op==DRM_IOCTL_MODE_MAP_DUMB){struct drm_mode_map_dumb *a=arg;
  if(a->handle!=77 || !f->owner_bo || a->pad)return bad(f);
 a->offset=8192;return 0;}
 if(op==DRM_IOCTL_MODE_DESTROY_DUMB){struct drm_mode_destroy_dumb *a=arg;
  if(a->handle!=77 || !f->owner_bo || f->target_import || f->export_live || (f->submits && !f->completed))return bad(f);

  f->owner_bo=0;++f->destroys;return 0;}
 return bad(f);
  /* ANY display/master/FB ioctl is a mock failure. */
}
static int map_owner(void *u,int fd,uint64_t offset,size_t bytes,void **out){struct fake *f=u;if(event(f))return -EIO;
 if(fd!=13 || offset!=8192 || bytes!=LM_TARGET_BYTES || !f->owner_bo || f->owner_maps)return bad(f);

 ++f->owner_maps;*out=f->data[0];return 0;}
static int unmap_owner(void *u,void *map,size_t bytes){struct fake *f=u;if(event(f))return -EIO;
 if(map!=f->data[0] || bytes!=LM_TARGET_BYTES || f->owner_unmaps || (f->submits && !f->completed))return bad(f);

 ++f->owner_unmaps;return 0;}
static int close_owner(void *u,int fd){struct fake *f=u;if(event(f))return -EIO;
 if(f->submits && !f->completed)return bad(f);

 if(fd==40 && f->export_live){f->export_live=0;++f->owner_closes;return 0;}
 if(fd==13 && f->owner_live){f->owner_live=f->owner_bo=0;++f->owner_closes;return 0;}return bad(f);
 }
static int extent(void *u,int fd,uint64_t *bytes,uint64_t *device,uint64_t *inode){struct fake *f=u;if(event(f))return -EIO;
 if(fd!=40 || !f->export_live)return bad(f);
 *bytes=f->bad_extent?LM_LOGICAL_BYTES:LM_TARGET_BYTES;*device=10;*inode=201;return 0;}
static int sync_owner(void *u,int fd,uint64_t flags){struct fake *f=u;
 if(flags&DMA_BUF_SYNC_END){if(!f->owner_epoch)return bad(f);
 f->owner_epoch=0;}
 if(event(f))return -EIO;
 if(fd!=40 || !f->export_live)return bad(f);

 if(flags==DMA_BUF_SYNC_WRITE){if(f->submits || f->owner_epoch)return bad(f);
 f->owner_epoch=1;++f->write_start;return 0;}
 if(flags==(DMA_BUF_SYNC_WRITE|DMA_BUF_SYNC_END)){++f->write_end;return 0;}
 if(flags==DMA_BUF_SYNC_READ){if(!f->completed || f->owner_epoch)return bad(f);
 f->owner_epoch=1;++f->read_start;return 0;}
 if(flags==(DMA_BUF_SYNC_READ|DMA_BUF_SYNC_END)){++f->read_end;return 0;}return bad(f);
 }
static void barrier(void *u){struct fake *f=u;++f->barriers;if(!f->owner_epoch)++f->bad;}
static void setup(struct fake *f,struct lm_context *c,struct lm_result *r,uint8_t *target,uint8_t *source)
{
 struct lt_ops gpu={.user=f,.open_render=open_render,.close_fd=close_render,.request=request,.map=map_render,.unmap=unmap_render,.now_ns=now,.wait_fd=wait_fd};
 struct lm_owner_ops owner={f,open_owner,request_owner,map_owner,unmap_owner,close_owner,extent,sync_owner,barrier};
 memset(f,0,sizeof(*f));memset(r,0,sizeof(*r));f->data[0]=target;f->data[1]=source;f->status=1;f->now=1000000000;
 lm_init(c,&gpu,&owner);
}
int main(int argc,char **argv)
{
 struct fake f;struct lm_context *c=malloc(sizeof(*c));struct lm_result *r=malloc(sizeof(*r));
 uint8_t *target=malloc(LM_TARGET_BYTES),*source=malloc(LP_BO_BYTES);unsigned calls;
 CHECK(c && r && target && source);
 if(argc==2 && !strcmp(argv[1],"--target-reference")){for(unsigned at=0;at<LM_TARGET_BYTES;++at)target[at]=lp_byte(0,at);int error=fwrite(target,1,LM_TARGET_BYTES,stdout)!=LM_TARGET_BYTES;free(c);free(r);free(target);free(source);return error;}
 if(argc!=1 && !(argc==2 && !strcmp(argv[1],"--fake-json")))return 2;
 setup(&f,c,r,target,source);CHECK(!lm_execute(c,r));calls=f.calls;
 if(argc==2){int error=lm_json(r,1);free(c);free(r);free(target);free(source);return error?1:0;}
 CHECK(r->state==LT_RETIRED && r->stage==26 && r->submit_attempts==1 && r->pixel_match && r->fence_status==1 && r->fence_checked);
 CHECK(r->view[0].crc32==769486069 && r->view[1].crc32==1748131220 && r->bytes_compared==16601088);
 CHECK(f.allocs==1 && f.maps==1 && f.owner_allocs==1 && f.owner_maps==1 && f.exports==1 && f.imports==1 && f.submits==1);
 CHECK(f.reads==1 && f.writes==1 && f.finis==2 && f.write_start==1 && f.write_end==1 && f.read_start==1 && f.read_end==1 && f.barriers==3);
 CHECK(f.destroys==1 && f.owner_closes==2 && f.owner_unmaps==1 && f.unmaps==1 && !f.bad && !f.render_live && !f.owner_live && !f.export_live);
 CHECK(lm_execute(c,r)==-EALREADY && f.calls==calls);
 for(unsigned at=1;at<=calls;++at){unsigned n;
  setup(&f,c,r,target,source);f.fail_at=at;CHECK(lm_execute(c,r)!=0 && f.hit && r->state!=LT_RETIRED && f.submits<=1);
  if(r->state==LT_QUARANTINED){CHECK(!f.unmaps && !f.owner_unmaps && !f.owner_closes && !f.destroys && f.render_live && f.owner_live && f.owner_bo && f.export_live && f.target_import && f.source_live);
   n=f.calls;CHECK(lm_cleanup(c)==-EBUSY && f.calls==n);}
  n=f.calls;CHECK(lm_execute(c,r)==-EALREADY && f.calls==n);
 }
 for(int i=1;i<=4;++i){setup(&f,c,r,target,source);f.invalid_fence=i;CHECK(lm_execute(c,r)!=0 && r->state==LT_QUARANTINED && f.submits==1 && !f.owner_closes && !f.owner_unmaps);}
 for(int i=-1;i<=0;++i){setup(&f,c,r,target,source);f.status=i;CHECK(lm_execute(c,r)!=0 && r->state==LT_QUARANTINED && !f.owner_closes);}
 for(int i=1;i<=3;++i){setup(&f,c,r,target,source);f.corrupt=i;CHECK(lm_execute(c,r)==-EBADMSG && r->state==LT_FAILED && f.destroys==1);}
 setup(&f,c,r,target,source);f.customer=1;CHECK(lm_execute(c,r)==-ENODEV && !f.owner_allocs && !f.allocs);
 for(int i=1;i<=13;++i){setup(&f,c,r,target,source);f.feature=i;CHECK(lm_execute(c,r)==-ENODEV && !f.owner_allocs && !f.allocs);}
 setup(&f,c,r,target,source);f.owner_name=1;CHECK(lm_execute(c,r)==-ENODEV && !f.owner_allocs);
 setup(&f,c,r,target,source);f.cap=1;CHECK(lm_execute(c,r)==-ENOTSUP && !f.owner_allocs);
 setup(&f,c,r,target,source);f.bad_logical=1;CHECK(lm_execute(c,r)==-ENOTSUP && r->allocation.size==LM_TARGET_BYTES && f.destroys==1 && !f.exports);
 setup(&f,c,r,target,source);f.bad_extent=1;CHECK(lm_execute(c,r)==-ENOTSUP && r->fd_bytes==LM_LOGICAL_BYTES && !f.owner_maps && !f.submits);
 setup(&f,c,r,target,source);f.bad_pitch=1;CHECK(lm_execute(c,r)==-ENOTSUP && r->allocation.pitch==7744 && f.destroys==1 && !f.exports);
 setup(&f,c,r,target,source);f.overflow=1;CHECK(lm_execute(c,r)==-EOVERFLOW && !f.submits && f.destroys==1);
 printf("{\"pass\":true,\"assertions\":%u,\"callback_ordinals\":%u,\"device_execution\":false,\"mock_rendering_only\":true}\n",checks,calls);
 free(c);free(r);free(target);free(source);return 0;
}
