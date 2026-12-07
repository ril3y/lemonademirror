/* SPDX-License-Identifier: MIT */
#include "csc.h"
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
    if(r[0].submit_offset!=188 || r[0].reloc_idx || r[0].reloc_offset!=256 || r[0].flags ||
       r[1].submit_offset!=196 || r[1].reloc_idx!=1 || r[1].reloc_offset!=64 || r[1].flags ||
       r[2].submit_offset!=204 || r[2].reloc_idx!=0 || r[2].reloc_offset!=2048 || r[2].flags)return -EINVAL;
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
        if(at>=2 || a->size!=LT_BO_BYTES || a->flags!=(ETNA_BO_CACHED|ETNA_BO_FORCE_MMU) || a->handle)return bad(f);
        ++f->new_count;
        if(f->bad_handle==1){a->handle=0;return 0;}
        if(f->bad_handle==2 && at==1){a->handle=11;return 0;}
        f->data[at]=calloc(1,LT_BO_BYTES);if(!f->data[at])return -ENOMEM;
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
    if(op==DRM_IOCTL_ETNAVIV_GEM_SUBMIT){struct drm_etnaviv_gem_submit *a=arg;uint32_t y,x;
        ++f->submits;
        if(f->submits!=1 || !f->live[0] || !f->live[1] || f->epoch[0] || f->epoch[1] || strict(a))return bad(f);
        if(f->submit_error)return f->submit_error;
        /* Independent integer color prediction, not a call to M0 reference.
         * It is a fake specification model, NOT evidence about hardware. */
        /* Forward transform emulation vs fixture inverse target lookup. */
        for(y=0;y<16;++y)for(x=0;x<32;++x){
            int yy=(int)f->data[1][256u+y*64u+x];yy=(yy<16?16:yy>235?235:yy)-16;
            size_t uv=2048u+(size_t)(y/2u)*64u+(x&~1u),dst=64u+(size_t)(31u-x)*64u+y*4u;
            int u0=(int)f->data[1][uv],v0=(int)f->data[1][uv+1u];unsigned ch;
            int value[3];u0=(u0<16?16:u0>240?240:u0)-128;v0=(v0<16?16:v0>240?240:v0)-128;
            value[0]=298*yy+519*u0+128;value[1]=298*yy-101*u0-209*v0+128;value[2]=298*yy+410*v0+128;
            for(ch=0;ch<3;++ch)f->data[0][dst+ch]=(uint8_t)(value[ch]<=0?0:value[ch]>=255*256?255:value[ch]/256);
            f->data[0][dst+3u]=255;
        }
        if(f->corrupt_target==1)f->data[0][0]^=1;
        if(f->corrupt_target==2)f->data[0][2111u]^=1;
        if(f->corrupt_target==3)memset(f->data[0],0,64);
        if(f->corrupt_source)f->data[1][LT_BO_BYTES-1u]^=1;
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
    if(fd!=7 || off<4096 || off>8192 || off%4096 || n!=LT_BO_BYTES)return bad(f);
    idx=(unsigned)(off/4096u-1u);if(!f->live[idx] || f->mapped[idx])return bad(f);
    if(f->null_map){*out=NULL;return 0;}
    f->mapped[idx]=1;*out=f->data[idx];return 0;
}
static int unmap(void *u,void *p,size_t n)
{
    struct fake *f=u;unsigned i;++f->unmaps;if(tick(f))return -EIO;
    if(n!=LT_BO_BYTES)return bad(f);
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
static void setup(struct fake *f,struct lt_context *c)
{
    struct lt_ops ops={f,open_render,close_fd,request,map,unmap,now_ns,wait_fd,NULL};
    memset(f,0,sizeof(*f));f->fence_status=1;f->now=1000000000u;lt_init(c,&ops);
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
static int packet_tests(void)
{
    struct lt_fixture f;struct lt_packet p;struct le2d_decline why;
    struct lt_binding b[2]={{1,1,4096,11},{2,1,4096,12}};struct drm_etnaviv_gem_submit a;unsigned i;
    CHECK(!lc_fixture(&f));CHECK(le2d_validate(&f.frame,&why)==LE2D_UNSUPPORTED);
    CHECK(lt_crc32(f.source,4096)==3368645937u && lt_crc32(f.expected,4096)==2005692926u);
    CHECK(!lc_build(&f.frame,b,2,&p));submit_from(&p,&a);CHECK(!strict(&a));
    CHECK(p.record.word_count==104 && p.record.reloc_count==3 && p.nr_bos==2 && p.nr_relocs==3);
    for(i=0;i<104;++i){p.record.words[i]^=1;CHECK(strict(&a)==-EINVAL);p.record.words[i]^=1;}
    for(i=0;i<44;++i){struct le2d_frame frame=f.frame;struct le2d_op *o=&frame.ops[0];
        switch(i){case 0:frame.abi=0;break;case 1:frame.frame_id=2;break;case 2:frame.scene_generation=2;break;
        case 3:frame.op_count=2;break;case 4:frame.target.format=LE2D_XR24;break;case 5:frame.target.width=31;break;
        case 6:frame.target.height=7;break;case 7:frame.target.modifier=1;break;case 8:frame.target.plane_count=2;break;
        case 9:frame.target.planes[0].storage_id=2;break;case 10:frame.target.planes[0].generation=2;break;
        case 11:frame.target.planes[0].bytes=8192;break;case 12:frame.target.planes[0].offset=0;break;
        case 13:frame.target.planes[0].stride=128;break;case 14:o->source.format=LE2D_AR24;break;
        case 15:o->source.width=16;break;case 16:o->source.height=8;break;case 17:o->source.modifier=1;break;
        case 18:o->source.plane_count=1;break;case 19:o->source.planes[0].storage_id=1;break;
        case 20:o->source.planes[0].generation=2;break;case 21:o->source.planes[0].bytes=8192;break;
        case 22:o->source.planes[0].offset=64;break;case 23:o->source.planes[0].stride=32;break;
        case 24:o->source.planes[1].storage_id=3;break;case 25:o->source.planes[1].generation=2;break;
        case 26:o->source.planes[1].bytes=8192;break;case 27:o->source.planes[1].offset=512;break;
        case 28:o->source.planes[1].stride=32;break;case 29:o->kind=LE2D_COPY;break;
        case 30:o->rotation=90;break;case 31:o->opacity=254;break;case 32:o->color=LE2D_BT709_LIMITED;break;
        case 33:o->argb=1;break;case 34:o->src.x=1;break;case 35:o->src.y=1;break;
        case 36:o->src.w=31;break;case 37:o->src.h=7;break;case 38:o->dst.x=1;break;
        case 39:o->dst.w=31;break;case 40:o->clip.x=1;break;case 41:o->clip.h=7;break;
        case 42:frame.op_count=0;break;default:o->clip.w=31;break;}
        CHECK(lc_build(&frame,b,2,&p)==-EINVAL && !p.record.word_count && !p.nr_bos && !p.nr_relocs);
    }
    {static const uint32_t wrong_angle[3]={0,90,180};unsigned k;
     for(k=0;k<3;++k){struct le2d_frame q=f.frame;q.ops[0].rotation=wrong_angle[k];CHECK(lc_build(&q,b,2,&p)==-EINVAL && !p.record.word_count);}}
    {struct le2d_frame q=f.frame;q.ops[0].source.planes[1].offset=1024;CHECK(lc_build(&q,b,2,&p)==-EINVAL && !p.record.word_count);}
    CHECK(!lc_build(&f.frame,b,2,&p));submit_from(&p,&a);
    for(i=0;i<3;++i){p.relocs[i].reloc_offset^=64;CHECK(strict(&a)==-EINVAL);p.relocs[i].reloc_offset^=64;}
    for(i=0;i<8;++i){struct lt_binding q[2];memcpy(q,b,sizeof(b));
        switch(i){case 0:q[0].handle=0;break;case 1:q[1].handle=11;break;case 2:q[0].bytes=8192;break;
        case 3:q[1].bytes=8192;break;case 4:q[0].id=2;break;case 5:q[1].id=1;break;
        case 6:q[0].generation=2;break;default:q[1].generation=2;break;}
        CHECK(lc_build(&f.frame,q,2,&p)==-EINVAL && !p.record.word_count);
    }
    CHECK(lc_fixture(NULL)==-EINVAL && lc_build(NULL,b,2,&p)==-EINVAL && !p.record.word_count);
    CHECK(lc_build(&f.frame,NULL,2,&p)==-EINVAL && lc_build(&f.frame,b,1,&p)==-EINVAL && lc_build(&f.frame,b,2,NULL)==-EINVAL);
    return 0;
}
static int execute_tests(void)
{
    struct fake f;struct lt_context c;struct lt_result r;unsigned i,at,total;char json[LT_RESULT_JSON_BYTES];
    setup(&f,&c);CHECK(!lc_execute(&c,"/dev/dri/renderD128",500,&r));total=f.calls;
    CHECK(r.state==LT_RETIRED && r.pixel_match && !r.error && !r.cleanup_error && !f.bad);
    CHECK(r.bytes_compared==8192 && r.crc32[0]==2005692926u && r.crc32[1]==3368645937u && r.fence_checked && r.fence_status==1);
    CHECK(f.submits==1 && f.prep_count==4 && f.fini_count==4 && !f.fd_live && !f.fence_live);
    CHECK(!lt_result_json(json,sizeof(json),LC_CASE,&r));destroy(&f);
    for(at=1;at<=total;++at){unsigned calls;int e;
        setup(&f,&c);f.fail_at=at;e=lc_execute(&c,"/dev/dri/renderD128",500,&r);
        CHECK(e && f.hit && !f.bad && f.submits<=1 && f.prep_count==f.fini_count);
        calls=f.calls;CHECK(lc_execute(&c,"/dev/dri/renderD128",500,&r)==-EALREADY && f.calls==calls);
        if(c.state==LT_QUARANTINED){CHECK(lc_cleanup(&c)==-EBUSY && !f.closes && !f.unmaps && f.mapped[0] && f.mapped[1]);
            CHECK(!r.bytes_compared && !f.reads && !r.captured_bo_bytes[0] && !r.captured_bo_bytes[1]);}
        else CHECK(c.cleanup_called);
        destroy(&f);
    }
    for(i=0;i<10;++i){setup(&f,&c);
        switch(i){case 0:f.submit_error=-ENOMEM;break;case 1:f.submit_error=-EINTR;break;
        case 2:f.fence_invalid=1;break;case 3:f.fence_invalid=2;break;case 4:f.fence_status=-EIO;break;
        case 5:f.fence_status=0;break;case 6:f.wait_error=-ETIMEDOUT;break;case 7:f.wait_error=-EINTR;break;
        case 8:f.wait_error=-ENODEV;break;default:f.clock_after_submit=1;break;}
        CHECK(lc_execute(&c,"/dev/dri/renderD128",500,&r)!=0 && c.state==LT_QUARANTINED);
        CHECK(f.submits==1 && !f.closes && !f.unmaps && !f.reads && !r.bytes_compared && !f.bad);
        CHECK(lc_cleanup(&c)==-EBUSY && f.live[0] && f.live[1]);destroy(&f);
    }
    for(i=0;i<4;++i){setup(&f,&c);if(i<3)f.corrupt_target=(int)i+1;else f.corrupt_source=1;
        CHECK(lc_execute(&c,"/dev/dri/renderD128",500,&r)==-EBADMSG && r.state==LT_FAILED && !r.pixel_match && !f.bad);
        CHECK(!r.cleanup_error && r.bytes_compared==8192 && r.captured_bo_bytes[0]==4096 && r.captured_bo_bytes[1]==4096);destroy(&f);
    }
    for(i=1;i<=13;++i){setup(&f,&c);f.feature_mutation=(int)i;
        CHECK(lc_execute(&c,"/dev/dri/renderD128",500,&r)==-ENODEV && !f.new_count && !f.submits && !f.bad);destroy(&f);}
    setup(&f,&c);f.bad_customer=1;CHECK(lc_execute(&c,"/dev/dri/renderD128",500,&r)==-ENODEV && !f.new_count);destroy(&f);
    for(i=0;i<5;++i){setup(&f,&c);
        if(i<2)f.bad_handle=(int)i+1;else if(i<4)f.bad_offset=(int)i-1;else f.null_map=1;
        CHECK(lc_execute(&c,"/dev/dri/renderD128",500,&r)!=0 && !f.submits && !f.bad && c.cleanup_called);destroy(&f);
    }
    setup(&f,&c);f.clock_after_complete=1;
    CHECK(lc_execute(&c,"/dev/dri/renderD128",500,&r)==-EIO && r.state==LT_FAILED && !f.bad && !f.reads && c.cleanup_called);destroy(&f);
    setup(&f,&c);c.state=LT_ATTEMPTED;CHECK(lc_cleanup(&c)==-EBUSY && !f.calls);c.state=LT_INFLIGHT;CHECK(lc_cleanup(&c)==-EBUSY && !f.calls);destroy(&f);
    setup(&f,&c);CHECK(lc_execute(&c,"/dev/dri/renderD128",100,&r)==-EINVAL && !f.calls);
    CHECK(lc_execute(&c,"/dev/dri/renderD129",500,&r)==-EINVAL && !f.calls);c.prime_role=1;
    CHECK(lc_execute(&c,"/dev/dri/renderD128",500,&r)==-EINVAL && !f.calls);destroy(&f);
    return 0;
}
int main(int argc,char **argv)
{
    if(argc==2 && !strcmp(argv[1],"--fake-json")){
        struct fake f;struct lt_context c;struct lt_result r;char json[LT_RESULT_JSON_BYTES];setup(&f,&c);
        if(lc_execute(&c,"/dev/dri/renderD128",500,&r) || lt_result_json(json,sizeof(json),LC_CASE,&r)){destroy(&f);return 2;}
        fputs(json,stdout);destroy(&f);return 0;
    }
    if(argc==2 && !strcmp(argv[1],"--fixture-json")){
        struct lt_fixture f;struct lt_packet p;struct lt_binding b[2]={{1,1,4096,11},{2,1,4096,12}};unsigned i;
        if(lc_fixture(&f)||lc_build(&f.frame,b,2,&p))return 2;
        printf("{\"source_hex\":\"");for(i=0;i<4096;++i)printf("%02x",(unsigned)f.source[i]);
        printf("\",\"target_hex\":\"");for(i=0;i<4096;++i)printf("%02x",(unsigned)f.expected[i]);
        printf("\",\"words\":[");for(i=0;i<p.record.word_count;++i)printf("%s%u",i?",":"",p.record.words[i]);puts("]}");return 0;
    }
    if(argc!=1)return 2;
    if(packet_tests() || execute_tests())return 1;
    printf("{\"pass\":true,\"checks\":%u,\"device_execution\":false,\"backend\":\"fake-csc-uapi\"}\n",checks);return 0;
}
