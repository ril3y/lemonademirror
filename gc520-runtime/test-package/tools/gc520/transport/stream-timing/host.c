/* SPDX-License-Identifier: MIT */
#include "timing.h"
#include "linux/sync_file.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"FAIL line%d: %s\n",__LINE__,#x);return 1;}}while(0)
struct fake {
 struct lq_context *context;uint8_t *target,*sources;unsigned calls,fail_at,hit,bad,submits,imports,acquires,releases,finishes;
 unsigned reads,writes,finis,snapshots,allocs,maps,unmaps,gem_closes,fd_closes,fence_closes;
 int render_live,target_live,import_live,fence_live,source_live,epoch,completed,current;
 int bad_customer,mutate,invalid_fence,status,wrong_pts,corrupt,no_reuse,bad_source,clock_back_at,clock_expire_at,clock_overflow;unsigned clock_calls;
 uint64_t now;unsigned submitted_calls,retired_calls;
};
static int event(struct fake *f){++f->calls;if(f->calls==f->fail_at){f->hit=1;return -EIO;}return 0;}
static int bad(struct fake *f){++f->bad;return -EPROTO;}
static int open_render(void *u,const char *path){struct fake *f=u;if(event(f))return -EIO;
 if(f->render_live || strcmp(path,"/dev/dri/renderD128"))return bad(f);
 f->render_live=1;return 7;}
static int close_fd(void *u,int fd){struct fake *f=u;if(event(f))return -EIO;
 if(fd==9 && f->fence_live && f->completed){f->fence_live=0;++f->fence_closes;return 0;}
 if(fd==7 && f->render_live){f->render_live=0;f->target_live=f->import_live=0;++f->fd_closes;return 0;}return bad(f);
 }
static int request(void *u,int fd,unsigned long op,void *arg)
{
 static const uint32_t features[]={0xe02c7eca,0xe9399eff,0xfe1fb2db,0xceff0080,0x10000005,0,0x20000,0,0,0,0,0,0};
 struct fake *f=u;
 if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_FINI){if(!f->epoch)return bad(f);
 f->epoch=0;++f->finis;}
 if(event(f))return -EIO;
 if(op==SYNC_IOC_FILE_INFO){struct sync_file_info *a=arg;if(fd!=9 || !f->fence_live || !f->source_live || f->epoch)return bad(f);

  a->status=f->status;f->completed=a->status==1;return 0;}
 if(fd!=7 || !f->render_live)return bad(f);

 if(op==DRM_IOCTL_VERSION){struct drm_version *a=arg;if(a->name_len<7)return bad(f);
 memcpy(a->name,"etnaviv",7);a->name_len=7;return 0;}
 if(op==DRM_IOCTL_ETNAVIV_GET_PARAM){struct drm_etnaviv_param *a=arg;
  if(a->param==ETNAVIV_PARAM_GPU_MODEL){if(a->pipe==0){a->value=0x600;return 0;}if(a->pipe==2){a->value=0x520;return 0;}return -ENXIO;}
  if(a->pipe!=2)return bad(f);

  if(a->param==ETNAVIV_PARAM_GPU_REVISION)a->value=0x5341;
  else if(a->param==ETNAVIV_PARAM_GPU_PRODUCT_ID)a->value=0x5202;
  else if(a->param==ETNAVIV_PARAM_GPU_CUSTOMER_ID)a->value=f->bad_customer?0x204u:0u;
  else if(a->param==ETNAVIV_PARAM_GPU_ECO_ID)a->value=0;
  else if(a->param>=ETNAVIV_PARAM_GPU_FEATURES_0 && a->param<ETNAVIV_PARAM_GPU_FEATURES_0+13u){
   uint32_t i=a->param-ETNAVIV_PARAM_GPU_FEATURES_0;a->value=features[i];if(f->mutate==(int)i+1)a->value^=1;
  }else return bad(f);
 return 0;}
 if(op==DRM_IOCTL_ETNAVIV_GEM_NEW){struct drm_etnaviv_gem_new *a=arg;
  if(f->allocs || a->size!=LP_BO_BYTES || a->flags!=(ETNA_BO_CACHED|ETNA_BO_FORCE_MMU) || a->handle)return bad(f);

  ++f->allocs;f->target_live=1;a->handle=11;return 0;}
 if(op==DRM_IOCTL_ETNAVIV_GEM_INFO){struct drm_etnaviv_gem_info *a=arg;if(a->handle!=11 || !f->target_live)return bad(f);
 a->offset=4096;return 0;}
 if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_PREP){struct drm_etnaviv_gem_cpu_prep *a=arg;
  if(a->handle!=11 || !f->target_live || f->epoch)return bad(f);

  if(a->op==ETNA_PREP_WRITE){if(f->submits)return bad(f);
 ++f->writes;}
  else if(a->op==ETNA_PREP_READ){if(!f->completed || (f->current!=0 && f->current!=31))return bad(f);
 ++f->reads;}
  else return bad(f);
 f->epoch=1;return 0;}
 if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_FINI)return 0;
 if(op==DRM_IOCTL_PRIME_FD_TO_HANDLE){struct drm_prime_handle *a=arg;
  if(a->fd!=40 || a->flags || a->handle || !f->source_live || f->import_live)return bad(f);

  f->import_live=1;a->handle=12;++f->imports;return 0;}
 if(op==DRM_IOCTL_ETNAVIV_GEM_SUBMIT){struct drm_etnaviv_gem_submit *a=arg;
  const struct drm_etnaviv_gem_submit_bo *b=(void *)(uintptr_t)a->bos;
  const struct drm_etnaviv_gem_submit_reloc *rel=(void *)(uintptr_t)a->relocs;
  if(!f->target_live || !f->source_live || !f->import_live || f->fence_live || f->epoch ||
    a->pipe!=2 || a->exec_state!=ETNA_PIPE_2D || a->nr_bos!=2 || a->nr_relocs!=3 || a->stream_size!=1774u*4u ||
    a->flags!=ETNA_SUBMIT_FENCE_FD_OUT || a->fence_fd!=-1 || a->fence || a->pmrs || a->nr_pmrs ||
    b[0].handle!=12 || b[0].flags!=1 || b[0].presumed || b[1].handle!=11 || b[1].flags!=3 || b[1].presumed ||
    rel[0].submit_offset!=188 || rel[0].reloc_offset || rel[0].reloc_idx || rel[0].flags ||
    rel[1].submit_offset!=196 || rel[1].reloc_offset!=64 || rel[1].reloc_idx!=1 || rel[1].flags ||
    rel[2].submit_offset!=204 || rel[2].reloc_offset!=2088960 || rel[2].reloc_idx || rel[2].flags)return bad(f);

  ++f->submits;f->submitted_calls=f->calls;f->completed=0;
  /* Fake copies the endpoint CPU prediction to test lifecycle/readback only;
   * it is NOT a hardware arithmetic oracle or a rendering qualification. */
  if(f->current==0 || f->current==31)memcpy(f->target,f->context->expected,LP_BO_BYTES);
  if(f->corrupt==f->current+1)f->target[64]^=1;
  if(f->invalid_fence==1)a->fence_fd=-1;
  else if(f->invalid_fence==2)a->fence_fd=7;
  else if(f->invalid_fence==3)a->fence_fd=40;
  else {a->fence_fd=9;f->fence_live=1;}return 0;}
 if(op==DRM_IOCTL_GEM_CLOSE){struct drm_gem_close *a=arg;
  if(a->handle==12 && f->import_live && (!f->submits || f->completed)){f->import_live=0;++f->gem_closes;return 0;}
  if(a->handle==11 && f->target_live && !f->fence_live){f->target_live=0;++f->gem_closes;return 0;}return bad(f);
 }
 return bad(f);

}
static int map(void *u,int fd,uint64_t offset,size_t bytes,void **out){struct fake *f=u;if(event(f))return -EIO;
 if(fd!=7 || offset!=4096 || bytes!=LP_BO_BYTES || !f->target_live || f->maps)return bad(f);

 ++f->maps;*out=f->target;return 0;}
static int unmap(void *u,void *ptr,size_t bytes){struct fake *f=u;if(event(f))return -EIO;
 if(ptr!=f->target || bytes!=LP_BO_BYTES || f->unmaps || f->fence_live)return bad(f);
 ++f->unmaps;return 0;}
static int now(void *u,uint64_t *out){struct fake *f=u;if(event(f))return -EIO;f->now+=1000000;++f->clock_calls;*out=f->now;
 if(f->clock_back_at==(int)f->clock_calls)*out=f->now-2000000;
 if(f->clock_expire_at==(int)f->clock_calls)*out=60000000000ull;
 if(f->clock_overflow)*out=UINT64_MAX-1u;
 return 0;}
static int wait_fd(void *u,int fd,uint64_t deadline){struct fake *f=u;if(event(f))return -EIO;
 if(fd!=9 || !f->fence_live || deadline<=f->now)return bad(f);
 return 0;}
static int acquire(void *u,uint32_t i,struct ld_source *s,uint64_t *pts,uint64_t *generation){struct fake *f=u;if(event(f))return -EIO;
 if(f->source_live || i!=f->acquires || f->import_live || f->fence_live)return bad(f);

 ++f->acquires;f->source_live=1;f->current=(int)i;f->completed=0;
 *s=(struct ld_source){.generation=1,.fd_bytes=3657728,.memory_bytes=3655712,.offset={0,2088960},.storage_device=10,
  .storage_inode=100u+(f->no_reuse?i:i%8u),.fourcc=LD_NV12,.width=1080,.height=1920,.pitch={1088,1088},
  .plane_count=2,.memory_count=1,.crop_width=1080,.crop_height=1920,.fd=40,.dmabuf=1,.producer_complete=1,
  .lease_held=1,.explicit_colorimetry=1,.bt601_limited=1,.progressive=1,.square_pixels=1,.linear_caps=1};
 switch(f->bad_source){case 1:s->generation=0;break;case 2:s->bt601_limited=0;break;case 3:s->modifier=1;break;case 4:s->pitch[0]=1080;break;case 5:s->crop_x=2;break;case 6:s->lease_held=0;break;case 7:s->producer_complete=0;break;case 8:s->offset[1]=UINT64_MAX;break;default:break;}
 *pts=ls_predictions[i].pts;*generation=(uint64_t)i+1u;if(f->wrong_pts)*pts+=1;return 0;}
static int snapshot(void *u,const struct ld_source *s,uint8_t *out,size_t bytes){struct fake *f=u;if(event(f))return -EIO;
 if(!f->source_live || s->fd!=40 || bytes!=LD_PACKED_BYTES || (f->current!=0 && f->current!=31))return bad(f);

 ++f->snapshots;memcpy(out,f->sources+(f->current==31?LD_PACKED_BYTES:0u),bytes);return 0;}
static int release(void *u){struct fake *f=u;if(event(f))return -EIO;
 if(f->import_live || f->fence_live)return bad(f);

 if(f->source_live){f->source_live=0;++f->releases;}f->retired_calls=f->calls;return 0;}
static int finish(void *u,int complete){struct fake *f=u;if(event(f))return -EIO;
 if(f->import_live || f->fence_live || f->source_live || (complete && f->releases!=32))return bad(f);
 ++f->finishes;return 0;}
static int setup(struct fake *f,struct lq_context *c,struct lq_result *r,uint8_t *source,uint8_t *target,uint8_t *before,uint8_t *after,uint8_t *expected)
{
 struct lt_ops ops={.user=f,.open_render=open_render,.close_fd=close_fd,.request=request,.map=map,.unmap=unmap,.now_ns=now,.wait_fd=wait_fd};
 struct lq_producer p={f,acquire,snapshot,release,finish};
 memset(f,0,sizeof(*f));memset(r,0,sizeof(*r));f->context=c;f->sources=source;f->target=target;f->status=1;f->now=1000000000;
 lq_init(c,&ops,&p,before,after,expected);return 0;
}
int main(void)
{
 struct fake f;struct lq_context *c=malloc(sizeof(*c));struct lq_result *r=malloc(sizeof(*r));
 uint8_t *source=malloc(2u*LD_PACKED_BYTES),*target=malloc(LP_BO_BYTES),*before=malloc(LD_PACKED_BYTES),*after=malloc(LD_PACKED_BYTES),*expected=malloc(LP_BO_BYTES);
 unsigned calls;
 CHECK(c && r && source && target && before && after && expected);
 CHECK(fread(source,1,2u*LD_PACKED_BYTES,stdin)==2u*LD_PACKED_BYTES && fgetc(stdin)==EOF);
 setup(&f,c,r,source,target,before,after,expected);CHECK(!lq_run(c,r));calls=f.calls;
 CHECK(r->state==LT_RETIRED && r->attempted==32 && r->completed==32 && r->retired==32 && r->imports==32 && r->releases==32);
 CHECK(r->allocated==1 && r->mapped==1 && f.allocs==1 && f.maps==1 && f.writes==1 && f.reads==2 && f.finis==3 && f.snapshots==4);
 CHECK(r->diagnostic_frames==2 && r->bytes_compared==22817792 && r->unique==8 && r->reused==24);
 CHECK(f.finishes==1 && !f.bad && f.fd_closes==1 && f.unmaps==1 && f.gem_closes==33 && f.fence_closes==32);
 CHECK(lq_run(c,r)==-EALREADY && f.calls==calls);
 for(unsigned i=0;i<32;++i){struct lq_frame *a=&r->frames[i];CHECK(a->index==i && a->stage==8 && !a->error && !a->cleanup_error && a->fence_checked && a->fence_status==1);
  CHECK(a->acquire_start<a->acquired && a->acquired<a->ready && a->ready<a->submitted && a->submitted<a->submit_return && a->submit_return<a->completed && a->completed<a->retired);}
 /* Every injectable callback ordinal, including cleanup and middle-frame
  * failures. A failing mock operation never grants another submit/retry. */
 for(unsigned at=1;at<=calls;++at){unsigned after_calls;
  setup(&f,c,r,source,target,before,after,expected);f.fail_at=at;
  CHECK(lq_run(c,r)!=0 && f.hit && f.submits<=32 && r->state!=LT_RETIRED);
  if(r->state==LT_QUARANTINED){CHECK(!f.finishes && !f.unmaps && !f.fd_closes && f.source_live && f.import_live);}
  after_calls=f.calls;CHECK(lq_run(c,r)==-EALREADY && f.calls==after_calls);
 }
 for(int mode=1;mode<=3;++mode){setup(&f,c,r,source,target,before,after,expected);f.invalid_fence=mode;
  CHECK(lq_run(c,r)!=0 && r->state==LT_QUARANTINED && f.submits==1 && !f.releases && !f.finishes && !f.unmaps);}
 for(int status=-1;status<=0;++status){setup(&f,c,r,source,target,before,after,expected);f.status=status;
  CHECK(lq_run(c,r)!=0 && r->state==LT_QUARANTINED && !f.releases && !f.finishes);}
 setup(&f,c,r,source,target,before,after,expected);f.bad_customer=1;CHECK(lq_run(c,r)==-ENODEV && !f.allocs && !f.submits);
 for(int i=1;i<=13;++i){setup(&f,c,r,source,target,before,after,expected);f.mutate=i;CHECK(lq_run(c,r)==-ENODEV && !f.allocs && !f.submits);}
 setup(&f,c,r,source,target,before,after,expected);f.wrong_pts=1;CHECK(lq_run(c,r)==-ESTALE && !f.submits);
 setup(&f,c,r,source,target,before,after,expected);f.no_reuse=1;CHECK(lq_run(c,r)==-ENODATA && r->retired==32 && f.finishes==1);
 for(int i=1;i<=32;i+=31){setup(&f,c,r,source,target,before,after,expected);f.corrupt=i;
  CHECK(lq_run(c,r)==-EBADMSG && r->state==LT_FAILED && f.finishes==1 && f.submits==(unsigned)i);}
 for(int i=1;i<=8;++i){setup(&f,c,r,source,target,before,after,expected);f.bad_source=i;
  CHECK(lq_run(c,r)==-ENOTSUP && !f.submits && f.finishes==1);}
 for(int i=2;i<=9;++i){setup(&f,c,r,source,target,before,after,expected);f.clock_back_at=i;
  CHECK(lq_run(c,r)==-EPROTO && f.submits<=1 && (i==7?r->state==LT_QUARANTINED:r->state==LT_FAILED));}
 setup(&f,c,r,source,target,before,after,expected);f.clock_overflow=1;
 CHECK(lq_run(c,r)==-EOVERFLOW && !f.allocs && !f.submits);
 for(int i=3;i<=5;++i){setup(&f,c,r,source,target,before,after,expected);f.clock_expire_at=i;
  CHECK(lq_run(c,r)==-ETIMEDOUT && !f.submits && f.finishes==1);}
 printf("{\"pass\":true,\"assertions\":%u,\"callback_ordinals\":%u,\"device_execution\":false,\"mock_rendering_only\":true}\n",checks,calls);
 free(c);free(r);free(source);free(target);free(before);free(after);free(expected);return 0;
}
