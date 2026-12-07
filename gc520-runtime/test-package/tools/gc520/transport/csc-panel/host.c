/* SPDX-License-Identifier: MIT */
#include "panel.h"
#include "linux/sync_file.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "golden.h"
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"FAIL line%d: %s\n",__LINE__,#x);return 1;}}while(0)
struct fake {
    unsigned calls,fail_at,hit,bad,submits,new_count,prep_count,fini_count,reads,closes,unmaps;
    int fd_live,fence_live,live[2],mapped[2],epoch[2];uint8_t *data[2];
    int submit_error,wait_error,fence_status,fence_invalid,clock_after_submit,clock_after_complete,completed;
    int bad_customer,feature_mutation,bad_handle,bad_offset,null_map,corrupt_target,corrupt_source;
    uint64_t now;
};
static int tick(struct fake *f)
{++f->calls;if(f->fail_at==f->calls){f->hit=1;return -EIO;}return 0;}
static int bad(struct fake *f)
{f->bad=1;return -EPROTO;}
static int index_handle(uint32_t h)
{return h==11u?0:h==12u?1:-1;}
static int open_render(void *u,const char *p)
{
    struct fake *f=u;if(tick(f))return -EIO;
    if(strcmp(p,"/dev/dri/renderD128") || f->fd_live)return bad(f);
    f->fd_live=1;return 7;
}
static int close_fd(void *u,int fd)
{
    struct fake *f=u;++f->closes;if(tick(f))return -EIO;
    if(fd==9 && f->fence_live){f->fence_live=0;return 0;}
    if(fd==7 && f->fd_live){f->fd_live=0;return 0;}return bad(f);
}
static int strict(const struct drm_etnaviv_gem_submit *a)
{
    const struct drm_etnaviv_gem_submit_bo *b=(const void *)(uintptr_t)a->bos;
    const struct drm_etnaviv_gem_submit_reloc *r=(const void *)(uintptr_t)a->relocs;
    const uint32_t *w=(const void *)(uintptr_t)a->stream;
    if(a->pipe!=2 || a->exec_state!=ETNA_PIPE_2D || a->nr_bos!=2 || a->nr_relocs!=3 ||
       a->stream_size!=sizeof(golden) || a->flags!=ETNA_SUBMIT_FENCE_FD_OUT || a->fence_fd!=-1 ||
       a->fence || a->pmrs || a->nr_pmrs || !b || !r || !w)return -EINVAL;
    if(b[0].handle!=12 || b[0].flags!=1 || b[0].presumed || b[1].handle!=11 || b[1].flags!=3 || b[1].presumed)return -EINVAL;
    if(r[0].submit_offset!=188 || r[0].reloc_idx || r[0].reloc_offset!=LP_Y_OFF || r[0].flags ||
       r[1].submit_offset!=196 || r[1].reloc_idx!=1 || r[1].reloc_offset!=64 || r[1].flags ||
       r[2].submit_offset!=204 || r[2].reloc_idx || r[2].reloc_offset!=LP_UV_OFF || r[2].flags)return -EINVAL;
    return memcmp(w,golden,sizeof(golden))?-EINVAL:0;
}
static int request(void *u,int fd,unsigned long op,void *arg)
{
    static const uint32_t features[]={0xe02c7eca,0xe9399eff,0xfe1fb2db,0xceff0080,0x10000005,0,0x20000,0,0,0,0,0,0};
    struct fake *f=u;int idx;
    if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_FINI){struct drm_etnaviv_gem_cpu_fini *a=arg;
        ++f->fini_count;idx=index_handle(a->handle);if(idx<0 || !f->epoch[idx])return bad(f);f->epoch[idx]=0;}
    if(tick(f))return -EIO;
    if(op==SYNC_IOC_FILE_INFO){struct sync_file_info *a=arg;
        if(fd!=9 || !f->fence_live || !f->submits || f->epoch[0] || f->epoch[1])return bad(f);
        a->status=f->fence_status;f->completed=a->status==1;return 0;}
    if(fd!=7 || !f->fd_live)return bad(f);
    if(op==DRM_IOCTL_VERSION){struct drm_version *a=arg;
        if(a->name_len<7)return bad(f);
        memcpy(a->name,"etnaviv",7);a->name_len=7;return 0;}
    if(op==DRM_IOCTL_ETNAVIV_GET_PARAM){struct drm_etnaviv_param *a=arg;
        if(a->param==ETNAVIV_PARAM_GPU_MODEL){if(a->pipe==0){a->value=0x600;return 0;}if(a->pipe==2){a->value=0x520;return 0;}return -ENXIO;}
        if(a->pipe!=2)return bad(f);
        if(a->param==ETNAVIV_PARAM_GPU_REVISION)a->value=0x5341;
        else if(a->param==ETNAVIV_PARAM_GPU_PRODUCT_ID)a->value=0x5202;
        else if(a->param==ETNAVIV_PARAM_GPU_CUSTOMER_ID)a->value=f->bad_customer?0x204u:0u;
        else if(a->param==ETNAVIV_PARAM_GPU_ECO_ID)a->value=0;
        else if(a->param>=ETNAVIV_PARAM_GPU_FEATURES_0 && a->param<ETNAVIV_PARAM_GPU_FEATURES_0+13u){
            uint32_t at=a->param-ETNAVIV_PARAM_GPU_FEATURES_0;a->value=features[at];if(f->feature_mutation==(int)at+1)a->value^=1;
        }else return bad(f);return 0;
    }
    if(op==DRM_IOCTL_ETNAVIV_GEM_NEW){struct drm_etnaviv_gem_new *a=arg;unsigned at=f->new_count;
        if(at>=2 || a->size!=LP_BO_BYTES || a->flags!=(ETNA_BO_CACHED|ETNA_BO_FORCE_MMU) || a->handle)return bad(f);
        ++f->new_count;
        if(f->bad_handle==1){a->handle=0;return 0;}
        if(f->bad_handle==2 && at==1){a->handle=11;return 0;}
        f->data[at]=calloc(1,LP_BO_BYTES);if(!f->data[at])return -ENOMEM;
        f->live[at]=1;a->handle=11u+at;return 0;
    }
    if(op==DRM_IOCTL_ETNAVIV_GEM_INFO){struct drm_etnaviv_gem_info *a=arg;idx=index_handle(a->handle);
        if(idx<0 || !f->live[idx])return bad(f);
        a->offset=(uint64_t)(idx+1)*4096u;
        if(f->bad_offset==1)++a->offset;
        if(f->bad_offset==2)a->offset=UINT64_MAX-4095u;
        return 0;
    }
    if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_PREP){struct drm_etnaviv_gem_cpu_prep *a=arg;idx=index_handle(a->handle);
        if(idx<0 || !f->live[idx] || !f->mapped[idx] || f->epoch[idx] ||
           (a->op!=ETNA_PREP_READ && a->op!=ETNA_PREP_WRITE) || a->timeout.tv_nsec<0 || a->timeout.tv_nsec>=1000000000 ||
           (uint64_t)a->timeout.tv_sec*1000000000u+(uint64_t)a->timeout.tv_nsec<f->now)return bad(f);
        if(a->op==ETNA_PREP_READ){if(!f->completed)return bad(f);++f->reads;}
        else if(f->submits)return bad(f);
        f->epoch[idx]=1;++f->prep_count;return 0;
    }
    if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_FINI)return 0;
    if(op==DRM_IOCTL_ETNAVIV_GEM_SUBMIT){struct drm_etnaviv_gem_submit *a=arg;uint32_t band,y,x;
        ++f->submits;
        if(f->submits!=1 || !f->live[0] || !f->live[1] || f->epoch[0] || f->epoch[1] || strict(a))return bad(f);
        if(f->submit_error)return f->submit_error;
        /* Band-by-band source READ, CSC then scatter; never lp_byte target. */
        for(band=0;band<1920;band+=16u)for(y=0;y<1080;++y)for(x=0;x<16;++x){
            uint32_t sx=1079u-y,sy=band+x;size_t yy=LP_Y_OFF+(size_t)sy*LP_SOURCE_PITCH+sx;
            size_t uv=LP_UV_OFF+(size_t)(sy/2u)*LP_SOURCE_PITCH+(sx&~1u),dst=64u+(size_t)y*7680u+(size_t)(band+x)*4u;
            int yc,uc,vc,v[3];unsigned ch;
            if(yy>=LP_BO_BYTES || uv+2u>LP_BO_BYTES || dst+4u>LP_BO_BYTES)return bad(f);
            yc=f->data[1][yy];uc=f->data[1][uv];vc=f->data[1][uv+1u];
            yc=(yc<16?16:yc>235?235:yc)-16;uc=(uc<16?16:uc>240?240:uc)-128;vc=(vc<16?16:vc>240?240:vc)-128;
            v[0]=298*yc+519*uc+128;v[1]=298*yc-101*uc-209*vc+128;v[2]=298*yc+410*vc+128;
            for(ch=0;ch<3;++ch)f->data[0][dst+ch]=(uint8_t)(v[ch]<=0?0:v[ch]>=255*256?255:v[ch]/256);
            f->data[0][dst+3u]=255;
        }
        if(f->corrupt_target==1)f->data[0][0]^=1;
        if(f->corrupt_target==2)f->data[0][64u+LP_IMAGE_BYTES-1u]^=1;
        if(f->corrupt_target==3)memset(f->data[0],0,64);
        if(f->corrupt_source){size_t off=f->corrupt_source==1?LP_BO_BYTES-1u:f->corrupt_source==2?LP_Y_OFF+LP_WIDTH:f->corrupt_source==3?LP_UV_OFF+LP_WIDTH:LP_Y_OFF;f->data[1][off]^=1;}
        if(f->fence_invalid==1)a->fence_fd=-1;
        else if(f->fence_invalid==2)a->fence_fd=7;
        else {a->fence_fd=9;f->fence_live=1;}return 0;
    }
    if(op==DRM_IOCTL_GEM_CLOSE){struct drm_gem_close *a=arg;idx=index_handle(a->handle);
        if(idx<0 || !f->live[idx])return bad(f);
        f->live[idx]=0;return 0;}
    return bad(f);
}
static int map(void *u,int fd,uint64_t off,size_t n,void **out)
{
    struct fake *f=u;unsigned idx;if(tick(f))return -EIO;
    if(fd!=7 || off<4096 || off>8192 || off%4096 || n!=LP_BO_BYTES)return bad(f);
    idx=(unsigned)(off/4096u-1u);if(!f->live[idx] || f->mapped[idx])return bad(f);
    if(f->null_map){*out=NULL;return 0;}
    f->mapped[idx]=1;*out=f->data[idx];return 0;
}
static int unmap(void *u,void *p,size_t n)
{
    struct fake *f=u;unsigned i;++f->unmaps;if(tick(f))return -EIO;
    if(n!=LP_BO_BYTES)return bad(f);
    for(i=0;i<2;++i)if(p==f->data[i] && f->mapped[i]){f->mapped[i]=0;return 0;}
    return bad(f);
}
static int now_ns(void *u,uint64_t *out)
{
    struct fake *f=u;if(tick(f))return -EIO;
    if((f->submits && !f->completed && f->clock_after_submit) || (f->completed && f->clock_after_complete))return -EIO;
    f->now+=1000;*out=f->now;return 0;
}
static int wait_fd(void *u,int fd,uint64_t deadline)
{
    struct fake *f=u;if(tick(f))return -EIO;
    if(fd!=9 || !f->fence_live || deadline<=f->now || deadline-f->now>500000000u)return bad(f);
    return f->wait_error;
}
static void setup(struct fake *f,struct lp_context *c)
{
    struct lt_ops ops={f,open_render,close_fd,request,map,unmap,now_ns,wait_fd,NULL};
    memset(f,0,sizeof(*f));f->fence_status=1;f->now=1000000000u;lp_init(c,&ops);
}
static void destroy(struct fake *f)
{free(f->data[0]);free(f->data[1]);f->data[0]=NULL;f->data[1]=NULL;}
static void submit_from(const struct lt_packet *p,struct drm_etnaviv_gem_submit *a)
{
    memset(a,0,sizeof(*a));a->pipe=2;a->exec_state=ETNA_PIPE_2D;a->nr_bos=p->nr_bos;a->nr_relocs=p->nr_relocs;
    a->stream_size=p->record.word_count*4u;a->stream=(uint64_t)(uintptr_t)p->record.words;
    a->bos=(uint64_t)(uintptr_t)p->bos;a->relocs=(uint64_t)(uintptr_t)p->relocs;
    a->flags=ETNA_SUBMIT_FENCE_FD_OUT;a->fence_fd=-1;
}
static int packet_tests(struct lp_job *j)
{
    struct lt_binding b[2]={{1,1,LP_BO_BYTES,11},{2,1,LP_BO_BYTES,12}};struct drm_etnaviv_gem_submit a;
    struct le2d_frame good;unsigned i;
    {static const uint32_t guard[]={0,255,LP_Y_OFF+LP_WIDTH,LP_UV_OFF-1u,LP_UV_OFF+LP_WIDTH,LP_SOURCE_END-1u,LP_SOURCE_END,LP_BO_BYTES-1u};
     static const uint32_t active[]={LP_Y_OFF,LP_Y_OFF+LP_WIDTH-1u,LP_Y_OFF+(LP_HEIGHT-1u)*LP_SOURCE_PITCH+LP_WIDTH-1u,LP_UV_OFF,LP_UV_OFF+(LP_HEIGHT/2u-1u)*LP_SOURCE_PITCH+LP_WIDTH-1u};
     for(i=0;i<sizeof(guard)/sizeof(guard[0]);++i)CHECK(lp_guard(1,guard[i]) && lp_byte(1,guard[i])==0x5a);
     for(i=0;i<sizeof(active)/sizeof(active[0]);++i)CHECK(!lp_guard(1,active[i]));
     CHECK(lp_guard(0,63) && !lp_guard(0,64) && !lp_guard(0,63u+LP_IMAGE_BYTES) && lp_guard(0,64u+LP_IMAGE_BYTES));}
    lp_frame(&good);CHECK(!lp_build(&good,b,2,&j->packet));submit_from(&j->packet,&a);CHECK(!strict(&a));
    CHECK(j->packet.record.word_count==LP_WORDS && j->packet.nr_bos==2 && j->packet.nr_relocs==3);
    for(i=0;i<LP_WORDS;++i){j->packet.record.words[i]^=1;CHECK(strict(&a)==-EINVAL);j->packet.record.words[i]^=1;}
    for(i=0;i<40;++i){struct le2d_frame f=good;struct le2d_op *o=&f.ops[0];
        switch(i){case 0:f.abi=0;break;case 1:f.op_count=0;break;case 2:f.op_count=2;break;
        case 3:f.frame_id=2;break;case 4:f.scene_generation=2;break;
        case 5:f.target.format=LE2D_XR24;break;case 6:f.target.width=1919;break;case 7:f.target.height=1079;break;
        case 8:f.target.modifier=1;break;case 9:f.target.plane_count=2;break;
        case 10:f.target.planes[0].offset=128;break;case 11:f.target.planes[0].bytes=LP_BO_BYTES-1u;break;
        case 12:f.target.planes[0].stride=7679;break;case 13:f.target.planes[0].generation=2;break;
        case 14:f.target.planes[0].storage_id=2;break;case 15:o->source.width=1079;break;
        case 16:o->source.height=1919;break;case 17:o->source.format=LE2D_AR24;break;
        case 18:o->source.modifier=1;break;case 19:o->source.plane_count=1;break;
        case 20:o->source.planes[0].stride=4352;break;case 21:o->source.planes[0].offset=0;break;
        case 22:o->source.planes[0].bytes=4096;break;case 23:o->source.planes[0].generation=2;break;
        case 24:o->source.planes[0].storage_id=1;break;case 25:o->kind=LE2D_COPY;break;
        case 26:o->rotation=90;break;case 27:o->opacity=254;break;case 28:o->color=LE2D_BT709_LIMITED;break;
        case 29:o->argb=1;break;case 30:o->src.x=1;break;case 31:o->src.y=1;break;
        case 32:o->src.w=1079;break;case 33:o->src.h=1919;break;case 34:o->dst.x=1;break;
        case 35:o->dst.w=1919;break;case 36:o->dst.h=1079;break;case 37:o->clip.x=1;break;
        case 38:o->clip.w=1919;break;default:o->clip.h=1079;break;}
        memset(&j->packet,0xa5,sizeof(j->packet));CHECK(lp_build(&f,b,2,&j->packet)==-EINVAL);
        CHECK(!j->packet.record.word_count && !j->packet.nr_bos && !j->packet.nr_relocs);
    }
    for(i=0;i<6;++i){struct le2d_frame f=good;struct le2d_plane *uv=&f.ops[0].source.planes[1];
        switch(i){case 0:uv->storage_id=3;break;case 1:uv->generation=2;break;case 2:uv->bytes=LP_BO_BYTES-1u;break;
        case 3:uv->offset=LP_UV_OFF-4096u;break;case 4:uv->stride=1080;break;default:uv->stride=4352;break;}
        CHECK(lp_build(&f,b,2,&j->packet)==-EINVAL && !j->packet.record.word_count && !j->packet.nr_relocs);
    }
    for(i=0;i<8;++i){struct lt_binding changed[2];memcpy(changed,b,sizeof(b));
        switch(i){case 0:changed[0].handle=0;break;case 1:changed[1].handle=11;break;
        case 2:changed[0].bytes=LP_BO_BYTES-1u;break;case 3:changed[1].bytes=LP_BO_BYTES+1u;break;
        case 4:changed[0].id=2;break;case 5:changed[1].generation=2;break;case 6:changed[0].id=3;break;
        default:changed[1].id=0;break;}
        CHECK(lp_build(&good,changed,2,&j->packet)==-EINVAL && !j->packet.record.word_count);
    }
    CHECK(!lp_build(&good,b,2,&j->packet));submit_from(&j->packet,&a);
    for(i=0;i<8;++i){
        switch(i){case 0:j->packet.relocs[0].submit_offset+=4;break;case 1:j->packet.relocs[1].reloc_idx=0;break;
        case 2:j->packet.relocs[0].reloc_offset=128;break;case 3:j->packet.relocs[0].flags=1;break;
        case 4:j->packet.bos[0].presumed=4096;break;case 5:j->packet.bos[1].flags=1;break;
        case 6:a.flags=0;break;default:a.exec_state=ETNA_PIPE_3D;break;}
        CHECK(strict(&a)==-EINVAL);CHECK(!lp_build(&good,b,2,&j->packet));submit_from(&j->packet,&a);
    }
    CHECK(lp_build(NULL,b,2,&j->packet)==-EINVAL && !j->packet.record.word_count);
    CHECK(lp_build(&good,NULL,2,&j->packet)==-EINVAL && !j->packet.record.word_count);
    CHECK(lp_build(&good,b,1,&j->packet)==-EINVAL && !j->packet.record.word_count);
    CHECK(lp_build(&good,b,2,NULL)==-EINVAL);
    return 0;
}
static int execute_tests(struct lp_job *j)
{
    struct fake f;struct lp_context c;struct lp_result r;unsigned i,total,at;char out[LP_JSON_BYTES];
    setup(&f,&c);CHECK(!lp_execute(&c,"/dev/dri/renderD128",500,j,&r));total=f.calls;
    CHECK(r.state==LT_RETIRED && r.pixel_match && !r.error && !r.cleanup_error && r.fence_checked && r.fence_status==1);
    CHECK(r.allocated_bos==2 && r.mapped_bos==2 && r.packet_words==1774 && r.bands==120);
    CHECK(r.bytes_compared==2u*LP_BO_BYTES && f.submits==1 && f.prep_count==4 && f.fini_count==4 && !f.bad && !f.fd_live && !f.fence_live);
    CHECK(r.view[0].bytes==LP_BO_BYTES && r.view[1].bytes==LP_BO_BYTES && r.view[0].crc32==3052559025u && r.view[1].crc32==1748131220u);
    CHECK(!lp_json(out,sizeof(out),&r) && strlen(out)<LP_JSON_BYTES);
    CHECK(lp_json(out,8,&r)==-ENOSPC && !out[0]);
    for(i=0;i<2;++i){unsigned q;r.view[i].sample_count=32;
        for(q=0;q<32;++q)r.view[i].samples[q]=(struct lp_sample){LP_BO_BYTES-1u,255,254};}
    CHECK(!lp_json(out,sizeof(out),&r) && strlen(out)<LP_JSON_BYTES);
    r.view[0].sample_count=LP_SAMPLES+1u;CHECK(lp_json(out,sizeof(out),&r)==-EINVAL && !out[0]);
    CHECK(lp_json(NULL,0,&r)==-EINVAL);destroy(&f);
    for(at=1;at<=total;++at){int e;unsigned calls;
        setup(&f,&c);f.fail_at=at;e=lp_execute(&c,"/dev/dri/renderD128",500,j,&r);
        CHECK(e && f.hit && !f.bad && f.submits<=1 && f.prep_count==f.fini_count);
        calls=f.calls;CHECK(lp_execute(&c,"/dev/dri/renderD128",500,j,&r)==-EALREADY && f.calls==calls);
        if(c.state==LT_QUARANTINED){CHECK(lp_cleanup(&c)==-EBUSY && !f.closes && !f.unmaps && f.mapped[0] && f.mapped[1]);
            CHECK(!r.bytes_compared && !r.view[0].bytes && !r.view[1].bytes && !f.reads);}
        else {CHECK(c.cleanup_called);}
        destroy(&f);
    }
    for(i=0;i<10;++i){setup(&f,&c);
        switch(i){case 0:f.submit_error=-ENOMEM;break;case 1:f.submit_error=-EINTR;break;
        case 2:f.fence_invalid=1;break;case 3:f.fence_invalid=2;break;case 4:f.fence_status=-EIO;break;
        case 5:f.fence_status=0;break;case 6:f.wait_error=-ETIMEDOUT;break;case 7:f.wait_error=-EINTR;break;
        case 8:f.wait_error=-ENODEV;break;default:f.clock_after_submit=1;break;}
        CHECK(lp_execute(&c,"/dev/dri/renderD128",500,j,&r) && c.state==LT_QUARANTINED);
        CHECK(f.submits==1 && !f.closes && !f.unmaps && !f.reads && !f.bad && !r.bytes_compared);
        CHECK(lp_cleanup(&c)==-EBUSY && f.live[0] && f.live[1] && f.mapped[0] && f.mapped[1]);destroy(&f);
    }
    for(i=0;i<7;++i){setup(&f,&c);if(i<3)f.corrupt_target=(int)i+1;else f.corrupt_source=(int)i-2;
        CHECK(lp_execute(&c,"/dev/dri/renderD128",500,j,&r)==-EBADMSG && r.state==LT_FAILED && !r.pixel_match && !f.bad);
        CHECK(!r.cleanup_error && r.bytes_compared==2u*LP_BO_BYTES && r.fence_status==1);
        if(i==2){CHECK(r.view[0].mismatches==64 && r.view[0].sample_count==32 && r.view[0].guard_mismatches==64);CHECK(!lp_json(out,sizeof(out),&r));}
        else if(i<2)CHECK(r.view[0].mismatches==1 && r.view[1].match);
        else {CHECK(r.view[1].mismatches==1 && r.view[0].match);CHECK(r.view[1].guard_mismatches==(i==6u?0u:1u));}
        destroy(&f);
    }
    for(i=1;i<=13;++i){setup(&f,&c);f.feature_mutation=(int)i;
        CHECK(lp_execute(&c,"/dev/dri/renderD128",500,j,&r)==-ENODEV && !f.new_count && !f.submits && !f.bad);destroy(&f);}
    setup(&f,&c);f.bad_customer=1;CHECK(lp_execute(&c,"/dev/dri/renderD128",500,j,&r)==-ENODEV && !f.new_count);destroy(&f);
    for(i=0;i<5;++i){setup(&f,&c);
        if(i<2)f.bad_handle=(int)i+1;else if(i<4)f.bad_offset=(int)i-1;else f.null_map=1;
        CHECK(lp_execute(&c,"/dev/dri/renderD128",500,j,&r) && !f.submits && !f.bad && c.cleanup_called);destroy(&f);}
    setup(&f,&c);f.clock_after_complete=1;
    CHECK(lp_execute(&c,"/dev/dri/renderD128",500,j,&r)==-EIO && r.state==LT_FAILED && !f.bad && !f.reads && c.cleanup_called);destroy(&f);
    setup(&f,&c);c.state=LT_ATTEMPTED;CHECK(lp_cleanup(&c)==-EBUSY && !f.calls);c.state=LT_INFLIGHT;
    CHECK(lp_cleanup(&c)==-EBUSY && !f.calls);destroy(&f);
    setup(&f,&c);f.now=UINT64_MAX-4000000000ull;
    CHECK(lp_execute(&c,"/dev/dri/renderD128",500,j,&r)==-EOVERFLOW && !f.new_count && !f.submits && !f.bad);destroy(&f);
    setup(&f,&c);CHECK(lp_execute(&c,"/dev/dri/renderD128",100,j,&r)==-EINVAL && !f.calls);
    CHECK(lp_execute(&c,"/dev/dri/renderD129",500,j,&r)==-EINVAL && !f.calls);
    CHECK(lp_execute(&c,"/dev/dri/renderD128",500,NULL,&r)==-EINVAL && !f.calls);destroy(&f);
    return 0;
}
int main(int argc,char **argv)
{
    struct lp_job *job=calloc(1,sizeof(*job));int e=0;
    if(!job)return 2;
    if(argc==2 && (!strcmp(argv[1],"--source-bytes") || !strcmp(argv[1],"--expected-bytes"))){
        uint8_t block[4096];uint32_t at=0;unsigned role=!strcmp(argv[1],"--source-bytes")?1u:0u;
        while(at<LP_BO_BYTES){uint32_t i,n=LP_BO_BYTES-at;if(n>sizeof(block))n=(uint32_t)sizeof(block);
            for(i=0;i<n;++i)block[i]=lp_byte(role,at+i);
            if(fwrite(block,1,n,stdout)!=n){free(job);return 2;}at+=n;}
        free(job);return 0;
    }
    if(argc==2 && !strcmp(argv[1],"--fake-json")){
        struct fake f;struct lp_context c;struct lp_result r;char out[LP_JSON_BYTES];setup(&f,&c);
        e=lp_execute(&c,"/dev/dri/renderD128",500,job,&r);
        if(e || lp_json(out,sizeof(out),&r)){destroy(&f);free(job);return 2;}
        fputs(out,stdout);destroy(&f);free(job);return 0;
    }
    if(argc==2 && !strcmp(argv[1],"--words-json")){
        struct lt_binding b[2]={{1,1,LP_BO_BYTES,11},{2,1,LP_BO_BYTES,12}};uint32_t i;
        lp_frame(&job->frame);if(lp_build(&job->frame,b,2,&job->packet)){free(job);return 2;}
        putchar('[');for(i=0;i<job->packet.record.word_count;++i)printf("%s%u",i?",":"",job->packet.record.words[i]);puts("]");free(job);return 0;
    }
    if(argc!=1){free(job);return 2;}
    e=packet_tests(job);if(!e)e=execute_tests(job);free(job);if(e)return e;
    printf("{\"pass\":true,\"checks\":%u,\"device_execution\":false,\"backend\":\"fake-uapi\"}\n",checks);return 0;
}
