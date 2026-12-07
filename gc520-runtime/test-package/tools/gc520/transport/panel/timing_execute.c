/* SPDX-License-Identifier: MIT */
#include "timing.h"
#include "linux/sync_file.h"
#include <errno.h>
#include <string.h>
#include <limits.h>
/* Helpers identical to qualified panel path; new loop is below. */
static int request(struct lp_context *c,unsigned long op,void *arg)
{return c->ops.request(c->ops.user,c->fd,op,arg);}
static int param(struct lp_context *c,uint32_t core,uint32_t p,uint64_t *v)
{struct drm_etnaviv_param a={core,p,0};int e=request(c,DRM_IOCTL_ETNAVIV_GET_PARAM,&a);if(!e)*v=a.value;return e;}
static int identify(struct lp_context *c,struct lp_result *r)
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
static void compare(const uint8_t *data,unsigned role,struct lp_view *v)
{
    uint32_t i,crc=UINT32_MAX;
    for(i=0;i<LP_BO_BYTES;++i){uint8_t actual=data[i],expected=lp_byte(role,i);unsigned bit;
        /* CRC, comparison and samples use THIS one read inside the same epoch. */
        crc^=actual;for(bit=0;bit<8;++bit)crc=(crc>>1)^((crc&1u)?0xedb88320u:0u);
        if(actual!=expected){
            ++v->mismatches;
            if(i<64u || i>=64u+LP_IMAGE_BYTES)++v->guard_mismatches;
            if(v->sample_count<LP_SAMPLES)v->samples[v->sample_count++]=(struct lp_sample){i,expected,actual};
        }
    }
    v->bytes=LP_BO_BYTES;v->crc32=~crc;v->match=v->mismatches==0;
}
int lp_timing_execute(struct lp_context *c,const char *path,uint32_t ms,struct lp_job *job,struct lp_timing_result *out)
{
    struct lt_binding b[2];struct lp_result *r;uint64_t now,deadline,series_end;
    unsigned i,ordinal;int e=0,match=1;
    if(!c || !out)return -EINVAL;
    memset(out,0,sizeof(*out));r=&out->base;r->view[0].match=-1;r->view[1].match=-1;
    if(c->state!=LT_NEW || c->cleanup_called){r->error=-EALREADY;r->state=c->state;return -EALREADY;}
    if(!job || !path || strcmp(path,"/dev/dri/renderD128") || ms!=500u || !c->ops.open_render ||
       !c->ops.close_fd || !c->ops.request || !c->ops.map || !c->ops.unmap || !c->ops.now_ns || !c->ops.wait_fd){r->error=-EINVAL;return -EINVAL;}
    r->stage=1;e=c->ops.now_ns(c->ops.user,&now);if(e)goto end;
    if(now>UINT64_MAX-5000000000ull){e=-EOVERFLOW;goto end;}deadline=now+5000000000ull;
    r->stage=2;c->fd=c->ops.open_render(c->ops.user,path);if(c->fd<0){e=c->fd;c->fd=-1;goto end;}
    c->state=LT_OPEN;r->stage=3;e=identify(c,r);if(e)goto end;
    for(i=0;i<2;++i){
        struct drm_etnaviv_gem_new n={LP_BO_BYTES,ETNA_BO_CACHED|ETNA_BO_FORCE_MMU,0};
        struct drm_etnaviv_gem_info m={0};uint32_t off;
        r->stage=4u+i*5u;e=request(c,DRM_IOCTL_ETNAVIV_GEM_NEW,&n);if(e)goto end;
        if(!n.handle || (i && n.handle==c->bo[0].handle)){e=-EPROTO;goto end;}
        c->bo[i].handle=n.handle;m.handle=n.handle;++r->allocated_bos;
        r->stage=5u+i*5u;e=request(c,DRM_IOCTL_ETNAVIV_GEM_INFO,&m);if(e)goto end;
        if(m.offset%4096u || m.offset>(uint64_t)INT64_MAX-LP_BO_BYTES){e=-EINVAL;goto end;}
        r->stage=6u+i*5u;e=c->ops.map(c->ops.user,c->fd,m.offset,LP_BO_BYTES,&c->bo[i].map);if(e)goto end;
        if(!c->bo[i].map){e=-EFAULT;goto end;}++r->mapped_bos;
        r->stage=7u+i*5u;e=prep(c,n.handle,ETNA_PREP_WRITE,deadline);if(e)goto end;
        if(i){uint8_t *data=c->bo[i].map;for(off=0;off<LP_BO_BYTES;++off)data[off]=lp_byte(1,off);}
        else memset(c->bo[i].map,0xa5,LP_BO_BYTES);
        r->stage=8u+i*5u;e=fini(c,n.handle);if(e)goto end;
        b[i]=(struct lt_binding){i+1u,1,LP_BO_BYTES,n.handle};
    }
    c->state=LT_ALLOCATED;lp_frame(&job->frame);
    r->stage=30;e=c->ops.now_ns(c->ops.user,&now);if(e)goto end;
    if(now>UINT64_MAX-6000000000ull){e=-EOVERFLOW;goto end;}series_end=now+6000000000ull;
    for(ordinal=0;ordinal<LP_TIMING_JOBS;++ordinal){
        struct drm_etnaviv_gem_submit a={0};struct sync_file_info info={0};struct lp_timing_sample sample={0};uint64_t wait_end;
        if(ordinal){int fd=c->fence_fd;
            r->stage=34;if(fd<0 || c->state!=LT_COMPLETED){e=-EPROTO;goto end;}
            c->fence_fd=-1;e=c->ops.close_fd(c->ops.user,fd);if(e)goto end;
        }
        /* Rebuild ONLY after the preceding known completion. This also resets
         * every userspace BO presumed hint/address word to zero each time. */
        r->stage=14;e=lp_build(&job->frame,b,2,&job->packet);if(e)goto end;
        r->packet_words=job->packet.record.word_count;r->bands=LP_BANDS;c->state=LT_PREPARED;
        a.pipe=r->core;a.exec_state=ETNA_PIPE_2D;a.nr_bos=job->packet.nr_bos;a.nr_relocs=job->packet.nr_relocs;
        a.stream_size=job->packet.record.word_count*4u;a.bos=(uint64_t)(uintptr_t)job->packet.bos;
        a.relocs=(uint64_t)(uintptr_t)job->packet.relocs;a.stream=(uint64_t)(uintptr_t)job->packet.record.words;
        a.flags=ETNA_SUBMIT_FENCE_FD_OUT;a.fence_fd=-1;
        r->stage=31;e=c->ops.now_ns(c->ops.user,&sample.start_ns);if(e)goto end;
        if(sample.start_ns>=series_end){e=-ETIMEDOUT;goto end;}
        if(ordinal && sample.start_ns<out->samples[ordinal-1u].completion_ns){e=-EPROTO;goto end;}
        r->stage=15;c->state=LT_ATTEMPTED;++r->submit_attempts;
        e=request(c,DRM_IOCTL_ETNAVIV_GEM_SUBMIT,&a);if(e)goto uncertain; /* Never retry. */
        if(a.fence_fd<0 || a.fence_fd==c->fd){e=-EPROTO;goto uncertain;}
        c->fence_fd=a.fence_fd;c->state=LT_INFLIGHT;
        r->stage=32;e=c->ops.now_ns(c->ops.user,&sample.return_ns);if(e)goto uncertain;
        if(sample.return_ns<sample.start_ns){e=-EPROTO;goto uncertain;}
        if(sample.return_ns>UINT64_MAX-500000000u){e=-EOVERFLOW;goto uncertain;}
        wait_end=sample.return_ns+500000000u;if(wait_end>series_end)wait_end=series_end;
        r->stage=17;e=c->ops.wait_fd(c->ops.user,c->fence_fd,wait_end);if(e)goto uncertain;
        r->stage=18;e=c->ops.request(c->ops.user,c->fence_fd,SYNC_IOC_FILE_INFO,&info);if(e)goto uncertain;
        r->fence_checked=1;r->fence_status=info.status;if(info.status!=1){e=-EIO;goto uncertain;}
        c->state=LT_COMPLETED;++out->completed_jobs;
        /* Completion is KNOWN even if the following clock/query fails. */
        r->stage=33;e=c->ops.now_ns(c->ops.user,&sample.completion_ns);if(e)goto end;
        if(sample.completion_ns<sample.return_ns){e=-EPROTO;goto end;}
        sample.latency_ns=sample.completion_ns-sample.start_ns;
        if(ordinal)sample.interval_ns=sample.completion_ns-out->samples[ordinal-1u].completion_ns;
        out->samples[ordinal]=sample;++out->recorded_jobs;
        if(sample.completion_ns>series_end){e=-ETIMEDOUT;goto end;}
    }
    r->stage=19;e=c->ops.now_ns(c->ops.user,&now);if(e)goto end;
    if(now>UINT64_MAX-5000000000ull){e=-EOVERFLOW;goto end;}deadline=now+5000000000ull;
    for(i=0;i<2;++i){int finish;
        r->stage=20u+i*2u;e=prep(c,c->bo[i].handle,ETNA_PREP_READ,deadline);if(e)goto end;
        compare(c->bo[i].map,i,&r->view[i]);r->bytes_compared+=r->view[i].bytes;if(!r->view[i].match)match=0;
        r->stage=21u+i*2u;finish=fini(c,c->bo[i].handle);r->view[i].fini_error=finish;if(finish){e=finish;goto end;}
    }
    r->pixel_match=match;if(!match)e=-EBADMSG;
    goto end;
uncertain:
    c->state=LT_QUARANTINED;r->error=e;r->state=c->state;return e;
end:
    r->error=e;r->cleanup_error=lp_cleanup(c);if(!e && r->cleanup_error)e=r->cleanup_error;
    r->error=e;c->state=(!e && out->completed_jobs==LP_TIMING_JOBS)?LT_RETIRED:LT_FAILED;r->state=c->state;return e;
}
