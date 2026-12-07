/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include "ring.h"
int qualified_native_host_main(void);
#define main qualified_native_host_main
#include "../native-decoded/host.c"
#undef main
struct suite;
struct bridge {struct suite *suite;unsigned index;};
struct suite {
 struct fake f[2];struct lx_context shadow[2];struct bridge bridge[2];struct vr_context *ring;
 unsigned calls,fail_at,hit,finished,finish_full,alias,render_opens,render_closes;
 uint64_t time;uint8_t *targets[2],*source;
};
static int step(struct bridge *b)
{struct suite *s=b->suite;++s->calls;if(s->calls==s->fail_at){++s->hit;return -EIO;}return 0;}
static int shift(const struct bridge *b){return (int)b->index*100;}
static struct fake *which(struct bridge *b){return &b->suite->f[b->index];}
static int w_open(void *u,const char *path)
{struct bridge *b=u;struct suite *s=b->suite;int e;if(step(b))return -EIO;e=open_render(&s->f[0],path);if(e>=0){s->f[1].render_live=1;++s->render_opens;}return e;}
static int w_close(void *u,int fd)
{struct bridge *b=u;struct suite *s=b->suite;if(step(b))return -EIO;
 if(fd==7){int e=close_render(&s->f[0],7);int other=close_render(&s->f[1],7);++s->render_closes;return e?e:other;}
 return close_render(&s->f[fd>=100?1:0],fd>=100?fd-100:fd);
}
static int w_request(void *u,int fd,unsigned long op,void *arg)
{
 struct bridge *b=u;struct suite *s=b->suite;unsigned slot=0;struct fake *f;int e;if(step(b))return -EIO;
 if(op==SYNC_IOC_FILE_INFO){slot=fd>=100?1u:0u;return request(&s->f[slot],fd-(int)slot*100,op,arg);}
 if(fd!=7)return -EPROTO;
 if(op==DRM_IOCTL_PRIME_FD_TO_HANDLE){struct drm_prime_handle copy=*(struct drm_prime_handle *)arg;slot=copy.fd>=100?1u:0u;copy.fd-=(int)slot*100;
  e=request(&s->f[slot],7,op,&copy);((struct drm_prime_handle *)arg)->handle=copy.handle?copy.handle+slot*100u:0;return e;}
 if(op==DRM_IOCTL_GEM_CLOSE){struct drm_gem_close copy=*(struct drm_gem_close *)arg;slot=copy.handle>=100u?1u:0u;copy.handle-=slot*100u;return request(&s->f[slot],7,op,&copy);}
 if(op==DRM_IOCTL_ETNAVIV_GEM_SUBMIT){struct drm_etnaviv_gem_submit *a=arg,copy=*a;struct drm_etnaviv_gem_submit_bo bos[2];unsigned old;
  slot=s->ring->pending_slot;f=&s->f[slot];old=f->submits;memcpy(bos,(void *)(uintptr_t)a->bos,sizeof(bos));
  for(unsigned i=0;i<2;++i)bos[i].handle-=slot*100u;
  copy.bos=(uint64_t)(uintptr_t)bos;
  f->submits=0;f->completed=0;e=request(f,7,op,&copy);f->submits+=old;a->fence_fd=copy.fence_fd>=0?copy.fence_fd+(int)slot*100:copy.fence_fd;return e;}
 return request(&s->f[0],7,op,arg);
}
static int w_map(void *u,int fd,uint64_t off,size_t bytes,void **out)
{struct bridge *b=u;return map_render(which(b),fd-shift(b),off,bytes,out);}
static int w_unmap(void *u,void *map,size_t bytes)
{struct bridge *b=u;return unmap_render(which(b),map,bytes);}
static int w_now(void *u,uint64_t *out)
{struct bridge *b=u;struct suite *s=b->suite;if(step(b))return -EIO;s->time+=1000000;which(b)->now=s->time-1000000;return now(which(b),out);}
static int w_wait(void *u,int fd,uint64_t deadline)
{struct bridge *b=u;if(step(b))return -EIO;return wait_fd(&b->suite->f[fd>=100?1:0],fd>=100?fd-100:fd,deadline);}
static int w_owner_open(void *u,const char *path)
{struct bridge *b=u;int e;if(step(b))return -EIO;e=open_owner(which(b),path);return e<0?e:e+shift(b);}
static int w_owner_request(void *u,int fd,unsigned long op,void *arg)
{
 struct bridge *b=u;int e;if(step(b))return -EIO;e=request_owner(which(b),fd-shift(b),op,arg);
 if(!e && op==DRM_IOCTL_PRIME_HANDLE_TO_FD)((struct drm_prime_handle *)arg)->fd+=shift(b);
 return e;
}
static int w_owner_map(void *u,int fd,uint64_t off,size_t bytes,void **out)
{struct bridge *b=u;if(step(b))return -EIO;return map_owner(which(b),fd-shift(b),off,bytes,out);}
static int w_owner_unmap(void *u,void *map,size_t bytes)
{struct bridge *b=u;if(step(b))return -EIO;return unmap_owner(which(b),map,bytes);}
static int w_owner_close(void *u,int fd)
{struct bridge *b=u;if(step(b))return -EIO;return close_owner(which(b),fd-shift(b));}
static int w_extent(void *u,int fd,uint64_t *bytes,uint64_t *dev,uint64_t *ino)
{struct bridge *b=u;int e;if(step(b))return -EIO;e=extent(which(b),fd-shift(b),bytes,dev,ino);if(!e && !b->suite->alias)*ino+=b->index;return e;}
static int w_sync(void *u,int fd,uint64_t flags)
{struct bridge *b=u;if(step(b))return -EIO;return sync_owner(which(b),fd-shift(b),flags);}
static void w_barrier(void *u){struct bridge *b=u;barrier(which(b));}
static int w_acquire(void *u,uint32_t index,struct ld_source *source,uint64_t *pts,uint64_t *generation)
{
 struct suite *s=u;struct bridge *b=&s->bridge[s->ring->pending_slot];struct fake *f=which(b);int e;if(step(b))return -EIO;
 f->snapshots=0;e=acquire(f,source);if(source->fd>=0)source->fd+=shift(b);
 *pts=(uint64_t)index*1000000000u/60u;*generation=(uint64_t)index+1u;return e;
}
static int w_snapshot(void *u,const struct ld_source *source,uint8_t *out,size_t bytes)
{
 struct suite *s=u;struct bridge *b=&s->bridge[s->ring->pending_slot];struct ld_source copy=*source;
 if(step(b))return -EIO;
 copy.fd-=shift(b);return snapshot(which(b),&copy,out,bytes);
}
static int w_release(void *u)
{
 struct suite *s=u;struct bridge *b=&s->bridge[s->ring->pending_slot];struct fake *f=which(b);int target,e;
 if(step(b))return -EIO;
 target=f->target_import;f->target_import=0;
 e=release(f);f->target_import=target;return e;
}
static int w_finish(void *u,int full)
{struct suite *s=u;if(step(&s->bridge[0]))return -EIO;++s->finished;s->finish_full=full?1u:0u;return 0;}
static void setup_ring(struct suite *s,struct vr_context *c,uint8_t *a,uint8_t *b,uint8_t *source,uint8_t *before,uint8_t *after,uint8_t *expected,uint8_t *target_readback)
{
 struct lt_ops gpu[2];struct lm_owner_ops owner[2];struct vr_producer producer={s,w_acquire,w_snapshot,w_release,w_finish};
 static struct vr_prediction predictions[32];
 memset(s,0,sizeof(*s));s->ring=c;s->targets[0]=a;s->targets[1]=b;s->source=source;s->time=1000000000;
 for(unsigned i=0;i<32;++i)predictions[i]=(struct vr_prediction){2022052628u,1755748580u};
 for(unsigned i=0;i<2;++i){struct bridge *v=&s->bridge[i];struct fake *f=&s->f[i];v->suite=s;v->index=i;
  f->data[0]=s->targets[i];f->data[1]=source;f->context=&s->shadow[i];f->status=1;s->shadow[i].expected=expected;
  gpu[i]=(struct lt_ops){.user=v,.open_render=w_open,.close_fd=w_close,.request=w_request,.map=w_map,.unmap=w_unmap,.now_ns=w_now,.wait_fd=w_wait};
  owner[i]=(struct lm_owner_ops){v,w_owner_open,w_owner_request,w_owner_map,w_owner_unmap,w_owner_close,w_extent,w_sync,w_barrier};
 }
 vr_init(c,&gpu[0],owner,&producer,predictions,before,after,expected,target_readback);
}
static int first_job(struct vr_context *c)
{int e=vr_setup(c);if(!e)e=vr_prefetch(c,0,0);if(!e)e=vr_draw(c,0);return e;}
int main(void)
{
 struct suite s;struct vr_context *c=malloc(sizeof(*c));
 uint8_t *a=malloc(LM_TARGET_BYTES),*b=malloc(LM_TARGET_BYTES),*source=malloc(LD_PACKED_BYTES),*before=malloc(LD_PACKED_BYTES),*after=malloc(LD_PACKED_BYTES),*expected=malloc(LM_TARGET_BYTES),*target_readback=malloc(LM_TARGET_BYTES);unsigned setup_calls,frame_calls,close_calls;
 CHECK(c && a && b && source && before && after && expected && target_readback);
 CHECK(fread(source,1,LD_PACKED_BYTES,stdin)==LD_PACKED_BYTES && fgetc(stdin)==EOF);
 setup_ring(&s,c,a,b,source,before,after,expected,target_readback);CHECK(!vr_setup(c));setup_calls=s.calls;
 CHECK(s.f[0].target_import && s.f[1].target_import && c->slots[0].owner.gpu.fd==7 && c->slots[1].owner.gpu.fd==7 && s.render_opens==1);
 CHECK(!vr_prefetch(c,0,0) && !vr_draw(c,0));frame_calls=s.calls;
 CHECK(!memcmp(target_readback,a,LM_TARGET_BYTES));
 CHECK(c->frames[0].fence_ns<=c->frames[0].owner_read_begin_ns && c->frames[0].owner_read_begin_ns<=c->frames[0].owner_read_end_ns && c->frames[0].owner_read_end_ns<=c->frames[0].compare_end_ns && c->frames[0].compare_end_ns<=c->frames[0].source_snapshot_end_ns && c->frames[0].source_snapshot_end_ns<=c->frames[0].source_retired_ns);
 CHECK(c->source_imports==1 && c->source_releases==1 && !s.f[0].source_live && s.f[0].target_import && !s.f[0].source_import);
 CHECK(!vr_commit(c,0) && vr_cleanup(c)==-EBUSY && !c->cleanup_called);
 CHECK(!vr_prefetch(c,1,1) && !vr_draw(c,1) && !vr_commit(c,1));
 /* Source metadata/prediction/import allowed while the destination is busy.
  * Verify its bytes and submit count have not changed; draw must refuse. */
 a[64]^=1;CHECK(!vr_prefetch(c,0,2));CHECK(a[64]!=(uint8_t)expected[64]);CHECK(s.f[0].submits==1 && c->slots[0].phase==VR_CONSUMER && s.f[0].source_live);
 CHECK(vr_draw(c,0)==-EBUSY && !c->failed && s.f[0].submits==1);
 CHECK(!vr_release(c,0,1) && !vr_draw(c,0) && !vr_commit(c,0));
 for(uint32_t i=3;i<VR_COUNT;++i){uint32_t slot=i%2u;
  CHECK(!vr_prefetch(c,slot,i));CHECK(vr_draw(c,slot)==-EBUSY);
  CHECK(!vr_release(c,slot,i-1u));CHECK(!vr_draw(c,slot) && !vr_commit(c,slot));}
 CHECK(c->submissions==33 && c->source_imports==33 && c->source_releases==33 && c->next_index==33);
 CHECK(!vr_release(c,0,33) && !vr_release(c,1,32));CHECK(!vr_cleanup(c));
 CHECK(s.finished==1 && s.finish_full==1 && s.f[0].owner_allocs==1 && s.f[1].owner_allocs==1 && !s.f[0].bad && !s.f[1].bad);
 CHECK(s.render_opens==1 && s.render_closes==1 && s.f[0].destroys==1 && s.f[1].destroys==1 && !s.f[0].render_live && !s.f[1].render_live);
 CHECK(c->slots[0].commits==17 && c->slots[0].releases==17 && c->slots[1].commits==16 && c->slots[1].releases==16);
 /* Fault every callback in initial pool setup + one real C-policy job. */
 for(unsigned at=1;at<=frame_calls;++at){unsigned n;
  setup_ring(&s,c,a,b,source,before,after,expected,target_readback);s.fail_at=at;
  CHECK(first_job(c)!=0 && s.hit && c->submissions<=1);
  if(c->quarantined){CHECK(s.f[0].owner_bo && s.f[1].owner_bo && s.f[0].source_live && s.f[0].target_import && s.f[1].target_import);
   n=s.calls;CHECK(vr_cleanup(c)==-EBUSY && s.calls==n && !s.finished && !s.f[0].owner_unmaps && !s.f[1].owner_unmaps);}
  else (void)vr_cleanup(c);
 }
 setup_ring(&s,c,a,b,source,before,after,expected,target_readback);CHECK(!first_job(c));CHECK(!vr_cleanup(c));close_calls=s.calls-frame_calls;
 for(unsigned at=frame_calls+1u;at<=frame_calls+close_calls;++at){
  setup_ring(&s,c,a,b,source,before,after,expected,target_readback);CHECK(!first_job(c));s.fail_at=at;
  CHECK(vr_cleanup(c)!=0 && s.hit && c->cleanup_called && c->failed);
 }
 for(int fault=1;fault<=5;++fault){setup_ring(&s,c,a,b,source,before,after,expected,target_readback);s.f[0].invalid_fence=fault;
  CHECK(first_job(c)!=0 && c->quarantined && vr_cleanup(c)==-EBUSY && !s.finished);}
 for(int status=-1;status<=0;++status){setup_ring(&s,c,a,b,source,before,after,expected,target_readback);s.f[0].status=status;
  CHECK(first_job(c)!=0 && c->quarantined && vr_cleanup(c)==-EBUSY);}
 for(int channel=1;channel<=3;++channel){setup_ring(&s,c,a,b,source,before,after,expected,target_readback);s.f[0].corrupt=channel;
  CHECK(first_job(c)==-EBADMSG && !c->quarantined && !c->next_index);(void)vr_cleanup(c);}
 for(int slot=0;slot<1;++slot)for(int word=1;word<=13;++word){setup_ring(&s,c,a,b,source,before,after,expected,target_readback);s.f[slot].feature=word;
  CHECK(vr_setup(c)==-ENODEV && !c->submissions);(void)vr_cleanup(c);}
 setup_ring(&s,c,a,b,source,before,after,expected,target_readback);s.f[0].partial=1;CHECK(first_job(c)==-EIO && !c->submissions);CHECK(!vr_cleanup(c) && s.f[0].releases==1);
 setup_ring(&s,c,a,b,source,before,after,expected,target_readback);s.f[0].overflow=1;CHECK(first_job(c)==-EOVERFLOW && !c->submissions);(void)vr_cleanup(c);
 setup_ring(&s,c,a,b,source,before,after,expected,target_readback);s.alias=1;CHECK(vr_setup(c)==-ESTALE && !c->submissions);(void)vr_cleanup(c);
 setup_ring(&s,c,a,b,source,before,after,expected,target_readback);CHECK(!first_job(c) && !vr_commit(c,0));CHECK(vr_release(c,0,2)==-EPROTO && c->failed);CHECK(vr_cleanup(c)==-EBUSY);CHECK(!vr_release(c,0,1));(void)vr_cleanup(c);
 setup_ring(&s,c,a,b,source,before,after,expected,target_readback);s.f[0].customer=1;CHECK(vr_setup(c)==-ENODEV && !c->submissions && !s.f[0].owner_allocs);(void)vr_cleanup(c);
 setup_ring(&s,c,a,b,source,before,after,expected,target_readback);c->expected=a;CHECK(vr_setup(c)==-EINVAL && !c->submissions);(void)vr_cleanup(c);
 setup_ring(&s,c,a,b,source,before,after,expected,target_readback);s.f[1].data[0]=a;CHECK(vr_setup(c)==-EINVAL && !c->submissions);(void)vr_cleanup(c);
 /* Snapshot storage must be private heap RAM, including full/partial aliases. */
 for(unsigned alias=0;alias<7;++alias){setup_ring(&s,c,a,b,source,before,after,expected,target_readback);
  c->target_readback=alias==0?expected:alias==1?before:alias==2?after:alias==3?a:alias==4?b:alias==5?expected+1:a+64;
  CHECK(vr_setup(c)==-EINVAL && !c->submissions);(void)vr_cleanup(c);}
 setup_ring(&s,c,a,b,source,before,after,expected,target_readback);c->target_readback=NULL;
 CHECK(vr_setup(c)==-EINVAL && !c->submissions);(void)vr_cleanup(c);
 printf("{\"pass\":true,\"assertions\":%u,\"setup_callbacks\":%u,\"setup_plus_frame_callbacks\":%u,\"cleanup_callbacks\":%u,\"frames_policy_tested\":33,\"target_allocations\":2,\"render_file_opens\":1,\"render_file_closes\":1,\"GPU_execution\":false,\"Wayland_connection\":false,\"source_fixture_repeated_for_policy_only\":true}\n",checks,setup_calls,frame_calls,close_calls);
 free(c);free(a);free(b);free(source);free(before);free(after);free(expected);free(target_readback);return 0;
}
