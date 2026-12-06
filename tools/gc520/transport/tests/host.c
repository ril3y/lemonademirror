/* SPDX-License-Identifier: MIT */
#include "le2d_transport.h"
#include "linux/sync_file.h"
#include "mock.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>

struct fake {
    unsigned calls,fail_at,hit,submits,closes,unmaps,new_count,bad;
    int driver_bad,core_missing,duplicate_core,revision_bad,product_bad,feature_bad,pe20_bad;
    int submit_error,fence_invalid,fence_status,wait_error,pixel_corrupt,source_corrupt;
    int duplicate_handle,offset_bad,prep_intr,query_error,feature_wide,customer_bad,eco_bad,mutated_word;
    unsigned prep_total,fini_attempts;
    int live[2],mapped[2],prepped[2],fd_live,fence_live;
    uint64_t now;
    uint8_t data[2][LT_BO_BYTES];
};
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"FAIL line%d %s\n",__LINE__,#x);return 1;}}while(0)
static int fail(struct fake *f)
{++f->calls;if(f->fail_at==f->calls){f->hit=1;return -EIO;}return 0;}
static int bad(struct fake *f){++f->bad;return -EPROTO;}
static int idx(uint32_t handle){return handle==11u?0:handle==12u?1:-1;}
static int f_open(void *u,const char *path)
{
    struct fake *f=u;if(fail(f))return -EIO;
    if(strcmp(path,"/dev/dri/renderD128"))return bad(f);
    f->fd_live=1;return 7;
}
static int f_close(void *u,int fd)
{
    struct fake *f=u;int e=fail(f);++f->closes;
    if(fd==7 && f->fd_live){f->fd_live=0;f->live[0]=f->live[1]=0;return e;}
    if(fd==9 && f->fence_live){f->fence_live=0;return e;}
    return bad(f);
}
static int f_map(void *u,int fd,uint64_t offset,size_t bytes,void **out)
{
    struct fake *f=u;int i=offset==0x1000u?0:offset==0x2000u?1:-1;
    *out=NULL;if(fail(f))return -EIO;
    if(fd!=7 || i<0 || !f->live[i] || f->mapped[i] || bytes!=LT_BO_BYTES)return bad(f);
    f->mapped[i]=1;*out=f->data[i];return 0;
}
static int f_unmap(void *u,void *p,size_t bytes)
{
    struct fake *f=u;int i=p==f->data[0]?0:p==f->data[1]?1:-1;
    ++f->unmaps;if(fail(f))return -EIO;
    if(i<0 || !f->mapped[i] || bytes!=LT_BO_BYTES)return bad(f);
    f->mapped[i]=0;return 0;
}
static int f_now(void *u,uint64_t *n)
{
    struct fake *f=u;if(fail(f))return -EIO;
    f->now+=1000000u;*n=f->now;return 0;
}
static int f_wait(void *u,int fd,uint64_t deadline)
{
    struct fake *f=u;if(fail(f))return -EIO;
    if(fd!=9 || !f->fence_live || deadline<=f->now || deadline-f->now>1000000000u)return bad(f);
    return f->wait_error;
}
static int f_submit(struct fake *f,struct drm_etnaviv_gem_submit *a)
{
    struct le2d_record r={0};struct mock_storage stores[2];uint32_t j;
    const struct drm_etnaviv_gem_submit_bo *b=(const void *)(uintptr_t)a->bos;
    const struct drm_etnaviv_gem_submit_reloc *v=(const void *)(uintptr_t)a->relocs;
    const uint32_t *words=(const void *)(uintptr_t)a->stream;
    ++f->submits;
    if(a->pipe!=2 || a->exec_state!=ETNA_PIPE_2D || a->flags!=ETNA_SUBMIT_FENCE_FD_OUT ||
       a->fence_fd!=-1 || a->pad || a->pmrs || a->nr_pmrs || !a->nr_bos || a->nr_bos>2 ||
       !a->nr_relocs || a->nr_relocs>LE2D_MAX_RELOCS || !a->stream_size ||
       a->stream_size>LE2D_MAX_WORDS*4u || a->stream_size%4u)return bad(f);
    r.abi=LE2D_ABI;r.frame_id=1;r.scene_generation=1;r.word_count=a->stream_size/4u;
    memcpy(r.words,words,a->stream_size);r.reloc_count=a->nr_relocs;
    for(j=0;j<a->nr_bos;++j){
        int i=idx(b[j].handle);
        if(i<0 || !f->live[i] || !f->mapped[i] || f->prepped[i] || b[j].presumed ||
           b[j].flags!=(i?LE2D_READ:(LE2D_READ|LE2D_WRITE)))return bad(f);
        if(j && b[j].handle==b[j-1].handle)return bad(f);
    }
    for(j=0;j<a->nr_relocs;++j){int i;
        if(v[j].flags || v[j].submit_offset%4u || v[j].submit_offset>=a->stream_size ||
           v[j].reloc_idx>=a->nr_bos || (j && v[j-1].submit_offset>=v[j].submit_offset))return bad(f);
        i=idx(b[v[j].reloc_idx].handle);if(i<0)return bad(f);
        r.relocs[j]=(struct le2d_reloc){v[j].submit_offset/4u,b[v[j].reloc_idx].flags,
            (uint64_t)i+1u,1,v[j].reloc_offset};
    }
    stores[0]=(struct mock_storage){1,1,f->data[0],LT_BO_BYTES};
    stores[1]=(struct mock_storage){2,1,f->data[1],LT_BO_BYTES};
    if(mock_execute(&r,stores,2))return bad(f);
    if(f->pixel_corrupt)f->data[0][0]^=1;
    if(f->source_corrupt)f->data[1][1]^=1;
    /* Emulate the kernel's QUEUED job followed by a late error. */
    if(f->submit_error)return f->submit_error;
    if(f->fence_invalid){a->fence_fd=f->fence_invalid==1?-1:7;return 0;}
    a->fence_fd=9;a->fence=42;f->fence_live=1;return 0;
}
static int f_request(void *u,int fd,unsigned long op,void *arg)
{
    struct fake *f=u;int e;
    if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_FINI)++f->fini_attempts;
    e=fail(f);if(e)return e;
    if(op==SYNC_IOC_FILE_INFO){struct sync_file_info *a=arg;
        if(fd!=9 || !f->fence_live || a->num_fences || a->sync_fence_info)return bad(f);
        a->status=f->fence_status;return 0;}
    if(fd!=7 || !f->fd_live)return bad(f);
    if(op==DRM_IOCTL_VERSION){struct drm_version *v=arg;
        if(v->name_len<8 || !v->name)return bad(f);
        memcpy(v->name,f->driver_bad?"not-etna":"etnaviv",8);v->name_len=f->driver_bad?8u:7u;return 0;}
    if(op==DRM_IOCTL_ETNAVIV_GET_PARAM){struct drm_etnaviv_param *a=arg;
        if(a->pipe>=ETNA_MAX_PIPES)return bad(f);
        if(a->param==ETNAVIV_PARAM_GPU_MODEL){
            if(a->pipe==0){a->value=0x600;return 0;}
            if(a->pipe==1 && f->duplicate_core){a->value=0x520;return 0;}
            if(a->pipe!=2 || f->core_missing)return f->query_error?-EINVAL:-ENXIO;
            a->value=0x520;return 0;
        }
        if(a->pipe!=2)return bad(f);
        if(a->param==ETNAVIV_PARAM_GPU_REVISION){a->value=f->revision_bad?1u:0x5341u;return 0;}
        if(a->param==ETNAVIV_PARAM_GPU_PRODUCT_ID){a->value=f->product_bad?1u:0x5202u;return 0;}
        if(a->param==ETNAVIV_PARAM_GPU_CUSTOMER_ID){a->value=f->customer_bad?0x204u:0u;return 0;}
        if(a->param==ETNAVIV_PARAM_GPU_ECO_ID){a->value=f->eco_bad?1u:0u;return 0;}
        if(a->param>=ETNAVIV_PARAM_GPU_FEATURES_0 && a->param<=ETNAVIV_PARAM_GPU_FEATURES_12){
            if(f->feature_wide){a->value=0x100000000ull;return 0;}
            static const uint32_t live_words[13]={0xe02c7ecau, 0xe9399effu, 0xfe1fb2dbu, 0xceff0080u, 0x10000005u, 0x00000000u, 0x00020000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u};
            uint32_t word=a->param-ETNAVIV_PARAM_GPU_FEATURES_0;
            a->value=live_words[word];
            if((word==0 && f->feature_bad) || (word==1 && f->pe20_bad))a->value=0;
            if(f->mutated_word==(int)word+1)a->value^=1u;
            return 0;}
        return bad(f);
    }
    if(op==DRM_IOCTL_ETNAVIV_GEM_NEW){struct drm_etnaviv_gem_new *a=arg;unsigned i=f->new_count++;
        if(i>=2 || a->size!=LT_BO_BYTES || a->flags!=(ETNA_BO_CACHED|ETNA_BO_FORCE_MMU))return bad(f);
        if(f->duplicate_handle && i==1){a->handle=11;return 0;}
        f->live[i]=1;a->handle=11u+i;return 0;}
    if(op==DRM_IOCTL_ETNAVIV_GEM_INFO){struct drm_etnaviv_gem_info *a=arg;int i=idx(a->handle);
        if(i<0 || !f->live[i] || a->pad)return bad(f);
        a->offset=(uint64_t)(i+1)*4096u+(f->offset_bad?1u:0u);return 0;}
    if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_PREP){struct drm_etnaviv_gem_cpu_prep *a=arg;int i=idx(a->handle);
        if(i<0 || !f->live[i] || !f->mapped[i] || f->prepped[i] ||
           (a->op!=ETNA_PREP_READ && a->op!=ETNA_PREP_WRITE) || a->timeout.tv_sec<0 ||
           a->timeout.tv_nsec<0 || a->timeout.tv_nsec>=1000000000 ||
           (uint64_t)a->timeout.tv_sec*1000000000u+(uint64_t)a->timeout.tv_nsec<f->now)return bad(f);
        if(f->prep_intr){--f->prep_intr;return -EINTR;}
        f->prepped[i]=1;++f->prep_total;return 0;}
    if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_FINI){struct drm_etnaviv_gem_cpu_fini *a=arg;int i=idx(a->handle);
        if(i<0 || !f->prepped[i] || a->flags)return bad(f);
        f->prepped[i]=0;return 0;}
    if(op==DRM_IOCTL_ETNAVIV_GEM_SUBMIT)return f_submit(f,arg);
    if(op==DRM_IOCTL_GEM_CLOSE){struct drm_gem_close *a=arg;int i=idx(a->handle);
        if(i<0 || !f->live[i] || a->pad)return bad(f);
        f->live[i]=0;return 0;}
    return bad(f);
}
static void setup(struct fake *f,struct lt_context *c)
{
    struct lt_ops ops={f,f_open,f_close,f_request,f_map,f_unmap,f_now,f_wait};
    memset(f,0,sizeof(*f));f->now=1000000000u;f->fence_status=1;lt_init(c,&ops);
}
static int success_and_faults(void)
{
    struct fake f;struct lt_context c;struct lt_result r;unsigned count,k,at;
    const uint32_t kinds[]={LE2D_CLEAR,LE2D_COPY,LE2D_OVER};
    for(k=0;k<3;++k){
        setup(&f,&c);CHECK(lt_execute(&c,"/dev/dri/renderD128",kinds[k],500,&r)==0);
        CHECK(r.bytes_compared==2*LT_BO_BYTES);
        CHECK(r.pixel_match && !r.error && !r.cleanup_error && r.state==LT_RETIRED && r.core==2);
        CHECK(f.submits==1 && !f.fd_live && !f.fence_live && !f.mapped[0] && !f.mapped[1] && !f.bad);
    }
    setup(&f,&c);CHECK(!lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r));count=f.calls;
    CHECK(count>30 && count<100);
    for(at=1;at<=count;++at){int e;unsigned before;
        setup(&f,&c);f.fail_at=at;e=lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r);
        CHECK(f.hit && e!=0 && f.submits<=1 && !f.bad);
        CHECK(f.prep_total==f.fini_attempts);
        before=f.calls;
        CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r)!=0);
        if(c.state==LT_QUARANTINED){
            CHECK(lt_cleanup(&c)==-EBUSY && f.calls==before);
            CHECK(f.fd_live && f.live[0] && f.live[1] && f.mapped[0] && f.mapped[1]);
        }else{CHECK(!f.fd_live);}
    }
    return 0;
}
static int negative_modes(void)
{
    struct fake f;struct lt_context c;struct lt_result r;unsigned i;int e;
    for(i=0;i<13;++i){setup(&f,&c);
        switch(i){case 0:f.driver_bad=1;break;case 1:f.core_missing=1;break;
        case 2:f.duplicate_core=1;break;case 3:f.revision_bad=1;break;
        case 4:f.product_bad=1;break;case 5:f.feature_bad=1;break;
        case 6:f.pe20_bad=1;break;case 7:f.duplicate_handle=1;break;case 8:f.offset_bad=1;break;
        case 9:f.query_error=1;break;case 10:f.feature_wide=1;break;case 11:f.customer_bad=1;break;default:f.eco_bad=1;break;}
        CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_COPY,500,&r)!=0);
        CHECK(!f.submits && !f.fd_live && !f.bad);
    }
    for(i=1;i<=13;++i){setup(&f,&c);f.mutated_word=(int)i;
        CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_CLEAR,500,&r)==-ENODEV);
        CHECK(!f.new_count && !f.submits && !f.fd_live && !f.bad);
    }
    for(i=0;i<9;++i){setup(&f,&c);
        switch(i){case 0:f.submit_error=-ENOMEM;break;case 1:f.submit_error=-EINTR;break;
        case 2:f.fence_invalid=1;break;case 3:f.fence_invalid=2;break;
        case 4:f.fence_status=-EIO;break;case 5:f.fence_status=0;break;
        case 6:f.wait_error=-ETIMEDOUT;break;case 7:f.wait_error=-EINTR;break;default:f.wait_error=-ENODEV;break;}
        e=lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r);
        CHECK(e && c.state==LT_QUARANTINED && f.submits==1 && !f.bad);
        CHECK(f.fd_live && f.mapped[0] && f.mapped[1] && !f.closes && !f.unmaps);
        CHECK(lt_cleanup(&c)==-EBUSY);
        CHECK(f.prep_total==2 && f.fini_attempts==2 && !r.pixel_match);
    }
    for(i=0;i<2;++i){setup(&f,&c);if(i)f.source_corrupt=1;else f.pixel_corrupt=1;
        CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r)==-EBADMSG);
        CHECK(!r.pixel_match && c.state==LT_FAILED && !f.fd_live && !f.bad);}
    setup(&f,&c);f.prep_intr=2;
    CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r)==0 && !f.bad);
    setup(&f,&c);f.prep_intr=10;
    CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r)==-EINTR && !f.submits && !f.bad);
    setup(&f,&c);f.now=UINT64_MAX-2000000u;
    CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r)==-EOVERFLOW && !f.fd_live && !f.submits);
    setup(&f,&c);
    CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_ROTATE,500,&r)==-EINVAL && !f.calls);
    CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,0,&r)==-EINVAL && !f.calls);
    CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,1001,&r)==-EINVAL && !f.calls);
    return 0;
}
static int build_checks(void)
{
    struct lt_fixture f;struct lt_packet p;struct lt_binding b[2]={{1,1,LT_BO_BYTES,11},{2,1,LT_BO_BYTES,12}};
    struct le2d_frame frame;uint32_t i;unsigned j;
    CHECK(!lt_fixture_make(LE2D_OVER,&f));frame=f.frame;
    CHECK(!lt_build(&frame,b,2,&p));CHECK(p.nr_bos==2 && p.nr_relocs==2);
    CHECK(p.bos[0].handle==12 && p.bos[0].flags==LE2D_READ && !p.bos[0].presumed);
    CHECK(p.bos[1].handle==11 && p.bos[1].flags==(LE2D_READ|LE2D_WRITE) && !p.bos[1].presumed);
    for(i=0;i<p.nr_relocs;++i){CHECK(p.relocs[i].submit_offset==p.record.relocs[i].word_index*4u);
        CHECK(p.relocs[i].reloc_offset==64 && !p.relocs[i].flags && !p.record.words[p.relocs[i].submit_offset/4u]);}
    frame.op_count=LE2D_MAX_OPS;for(i=1;i<frame.op_count;++i)frame.ops[i]=frame.ops[0];
    CHECK(!lt_build(&frame,b,2,&p) && p.nr_bos==2 && p.nr_relocs==LE2D_MAX_RELOCS);
    for(i=1;i<p.nr_relocs;++i)CHECK(p.relocs[i-1].submit_offset<p.relocs[i].submit_offset);
    for(j=0;j<8;++j){struct lt_binding changed[2];frame=f.frame;memcpy(changed,b,sizeof(b));
        switch(j){case 0:changed[0].bytes--;break;case 1:changed[1].generation++;break;
        case 2:changed[1].handle=11;break;case 3:changed[1].id=1;break;
        case 4:changed[1].handle=0;break;case 5:changed[1].bytes=LT_MAX_BYTES+1u;break;
        case 6:frame.ops[0].opacity=128;break;default:frame.target.planes[0].offset=UINT64_MAX;break;}
        CHECK(lt_build(&frame,changed,2,&p)!=0 && !p.nr_bos && !p.nr_relocs && !p.record.word_count);
    }
    return 0;
}

static int packet_state(const struct lt_packet *p,uint32_t reg,uint32_t *out)
{
    uint32_t pos=0;int found=0;
    while(pos<p->record.word_count){uint32_t h=p->record.words[pos];
        if((h>>27)==1){
            if(pos+2>p->record.word_count || (h&0x07ff0000u)!=0x00010000u)return -1;
            if((h&0xffffu)*4u==reg){*out=p->record.words[pos+1];found=1;}pos+=2;
        }else if(h==0x20000100u){if(pos+4>p->record.word_count)return -1;pos+=4;}
        else return -1;
    }
    return found?0:-1;
}
static int copy_qualification(void)
{
    struct fake f;struct lt_context c;struct lt_result r;struct lt_fixture fixture;
    struct lt_packet p;struct lt_binding binds[2]={{1,1,LT_BO_BYTES,11},{2,1,LT_BO_BYTES,12}};
    const uint32_t states[][2]={{0x1204,32},{0x120c,0x06000000u},{0x1210,0x00010001u},
        {0x1214,0x00040004u},{0x1234,0x2006},{0x125c,0x0030ccccu},
        {0x1260,0x00010003u},{0x1264,0x00050006u},{0x127c,0},{0x1280,0},
        {0x12bc,0},{0x12d0,0}};
    size_t j;uint32_t value;unsigned count,at,i;
    CHECK(!lt_fixture_make(LE2D_COPY,&fixture));
    CHECK(memcmp(fixture.initial,fixture.expected,LT_BO_BYTES)!=0);
    CHECK(lt_crc32(fixture.source,LT_BO_BYTES)==2044969099u);
    CHECK(lt_crc32(fixture.expected,LT_BO_BYTES)==442182194u);
    CHECK(!lt_build(&fixture.frame,binds,2,&p));
    CHECK(p.nr_bos==2 && p.nr_relocs==2 && p.record.reloc_count==2);
    CHECK(p.bos[0].handle==12 && p.bos[0].flags==LE2D_READ && !p.bos[0].presumed);
    CHECK(p.bos[1].handle==11 && p.bos[1].flags==(LE2D_READ|LE2D_WRITE) && !p.bos[1].presumed);
    CHECK(p.relocs[0].submit_offset<p.relocs[1].submit_offset &&
        p.relocs[0].reloc_idx==0 && p.relocs[1].reloc_idx==1 &&
        p.relocs[0].reloc_offset==64 && p.relocs[1].reloc_offset==64);
    for(j=0;j<sizeof(states)/sizeof(states[0]);++j){
        value=UINT32_MAX;CHECK(!packet_state(&p,states[j][0],&value));CHECK(value==states[j][1]);
    }
    setup(&f,&c);CHECK(!lt_execute(&c,"/dev/dri/renderD128",LE2D_COPY,500,&r));
    CHECK(r.state==LT_RETIRED && r.pixel_match && !r.error && !r.cleanup_error && r.bytes_compared==8192u);
    CHECK(r.crc32[0]==442182194u && r.crc32[1]==2044969099u);
    CHECK(f.submits==1 && f.prep_total==4 && f.fini_attempts==4 && !f.fd_live && !f.bad);
    count=f.calls;CHECK(count>30 && count<100);
    for(at=1;at<=count;++at){int e;unsigned calls;
        setup(&f,&c);f.fail_at=at;e=lt_execute(&c,"/dev/dri/renderD128",LE2D_COPY,500,&r);
        CHECK(e && f.hit && !f.bad && f.submits<=1 && f.prep_total==f.fini_attempts);
        calls=f.calls;CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_COPY,500,&r)!=0);
        CHECK(f.calls==calls);
        if(c.state==LT_QUARANTINED){
            CHECK(lt_cleanup(&c)==-EBUSY && f.calls==calls);
            CHECK(f.fd_live && f.live[0] && f.live[1] && f.mapped[0] && f.mapped[1]);
        }else CHECK(!f.fd_live);
    }
    for(i=0;i<9;++i){setup(&f,&c);
        switch(i){case 0:f.submit_error=-ENOMEM;break;case 1:f.submit_error=-EINTR;break;
        case 2:f.fence_invalid=1;break;case 3:f.fence_invalid=2;break;
        case 4:f.fence_status=-EIO;break;case 5:f.fence_status=0;break;
        case 6:f.wait_error=-ETIMEDOUT;break;case 7:f.wait_error=-EINTR;break;default:f.wait_error=-ENODEV;break;}
        CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_COPY,500,&r)!=0);
        CHECK(c.state==LT_QUARANTINED && f.submits==1 && !f.closes && !f.unmaps && !f.bad);
        CHECK(f.prep_total==2 && f.fini_attempts==2 && !r.bytes_compared && !r.pixel_match);
        CHECK(lt_cleanup(&c)==-EBUSY);
    }
    for(i=0;i<2;++i){setup(&f,&c);if(i)f.source_corrupt=1;else f.pixel_corrupt=1;
        CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_COPY,500,&r)==-EBADMSG);
        CHECK(!r.pixel_match && !f.fd_live && !f.bad);}
    for(i=1;i<=13;++i){setup(&f,&c);f.mutated_word=(int)i;
        CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_COPY,500,&r)==-ENODEV);
        CHECK(!f.new_count && !f.submits && !f.fd_live && !f.bad);}
    setup(&f,&c);f.customer_bad=1;
    CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_COPY,500,&r)==-ENODEV && !f.new_count && !f.submits);
    return 0;
}


static uint32_t fixture_pixel(const uint8_t *p,uint32_t x,uint32_t y)
{
    size_t o=64u+(size_t)y*32u+(size_t)x*4u;
    return (uint32_t)p[o]|((uint32_t)p[o+1]<<8)|((uint32_t)p[o+2]<<16)|((uint32_t)p[o+3]<<24);
}
static int alpha_qualification(void)
{
    struct lt_fixture f,copy_f;struct lt_packet p;
    struct lt_binding b[2]={{1,1,LT_BO_BYTES,11},{2,1,LT_BO_BYTES,12}};
    struct fake fake;struct lt_context c;struct lt_result r;
    /* Independent fixed pixel anchors: dx,dy,sx,sy,source,initial,expected. */
    const uint32_t pixels[][7]={
        {3,1,2,1,0x80242a40u,0x80204080u,0xc0344a80u},
        {4,1,3,1,0xfe6c547fu,0xff3f7fffu,0xff6c5480u},
        {5,1,4,1,0xff91557fu,0x01000001u,0xff91557fu},
        {3,2,2,2,0xfe48547fu,0xfe3f7ffeu,0xff485480u},
        {4,2,3,2,0xff6d557fu,0x00000000u,0xff6d557fu},
        {5,2,4,2,0x00000000u,0x7f1f3f7fu,0x7f1f3f7fu},
        {3,3,2,3,0xff48557fu,0xff3f7fffu,0xff48557fu},
        {4,3,3,3,0x00000000u,0x01000001u,0x01000001u},
        {5,3,4,3,0x01000000u,0x80204080u,0x8020407fu},
        {3,4,2,4,0x00000000u,0x00000000u,0x00000000u},
        {4,4,3,4,0x01000000u,0x7f1f3f7fu,0x801f3f7fu},
        {5,4,4,4,0x7f482a3fu,0xfe3f7ffeu,0xfe686abeu}
    };
    const uint32_t state[][2]={{0x127c,1},{0x1280,0x31000000u},{0x12c8,0},
        {0x12cc,0},{0x12d0,0},{0x12bc,0},{0x120c,0x06000000u},{0x1234,0x2006u}};
    unsigned i,alpha_seen=0,intermediate=0;uint32_t value;
    CHECK(!lt_fixture_make(LE2D_OVER,&f));CHECK(!lt_fixture_make(LE2D_COPY,&copy_f));
    CHECK(lt_crc32(f.source,LT_BO_BYTES)==2044969099u && lt_crc32(f.expected,LT_BO_BYTES)==895132253u);
    CHECK(memcmp(f.initial,f.expected,LT_BO_BYTES)!=0 && memcmp(copy_f.expected,f.expected,LT_BO_BYTES)!=0);
    for(i=0;i<12;++i){uint32_t a=pixels[i][4]>>24;
        CHECK(fixture_pixel(f.source,pixels[i][2],pixels[i][3])==pixels[i][4]);
        CHECK(fixture_pixel(f.initial,pixels[i][0],pixels[i][1])==pixels[i][5]);
        CHECK(fixture_pixel(f.expected,pixels[i][0],pixels[i][1])==pixels[i][6]);
        alpha_seen|=a==0?1u:a==1?2u:a==127?4u:a==128?8u:a==254?16u:a==255?32u:0u;
        if(!a)CHECK(pixels[i][6]==pixels[i][5]);
        else if(a==255u)CHECK(pixels[i][6]==pixels[i][4]);
        else if(pixels[i][6]!=pixels[i][5] && pixels[i][6]!=pixels[i][4])++intermediate;
    }
    CHECK(alpha_seen==63u && intermediate>0);
    CHECK(!lt_build(&f.frame,b,2,&p));
    CHECK(p.nr_bos==2 && p.nr_relocs==2 && p.bos[0].flags==LE2D_READ &&
        p.bos[1].flags==(LE2D_READ|LE2D_WRITE) && !p.bos[0].presumed && !p.bos[1].presumed);
    for(i=0;i<8;++i){value=UINT32_MAX;CHECK(!packet_state(&p,state[i][0],&value));CHECK(value==state[i][1]);}
    setup(&fake,&c);CHECK(!lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r));
    CHECK(r.state==LT_RETIRED && r.pixel_match && !r.error && !r.cleanup_error && r.bytes_compared==8192u);
    CHECK(r.crc32[0]==895132253u && r.crc32[1]==2044969099u && fake.submits==1 && !fake.bad);
    CHECK(fake.prep_total==4 && fake.fini_attempts==4 && !fake.fd_live);
    for(i=0;i<5;++i){struct le2d_frame altered=f.frame;
        if(i==0)altered.ops[0].opacity=0;
        if(i==1)altered.ops[0].opacity=128;
        if(i==2)altered.ops[0].opacity=254;
        if(i==3)altered.target.format=LE2D_XR24;
        if(i==4)altered.ops[0].source.format=LE2D_XR24;
        CHECK(lt_build(&altered,b,2,&p)==-EINVAL && !p.nr_bos && !p.nr_relocs && !p.record.word_count);
    }
    for(i=1;i<=13;++i){setup(&fake,&c);fake.mutated_word=(int)i;
        CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r)==-ENODEV);
        CHECK(!fake.new_count && !fake.submits && !fake.fd_live && !fake.bad);}
    setup(&fake,&c);fake.customer_bad=1;
    CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r)==-ENODEV && !fake.new_count && !fake.submits);
    return 0;
}

int main(void)
{
    unsigned i;struct lt_fixture f;
    CHECK(lt_crc32((const uint8_t *)"123456789",9)==0xcbf43926u);
    if(success_and_faults()||negative_modes()||build_checks()||copy_qualification()||alpha_qualification())return 1;
    printf("{\"pass\":true,\"checks\":%u,\"device_execution\":false,\"backend\":\"fake-uapi\",\"gpu_qualified\":false,\"fixtures\":[",checks);
    for(i=LE2D_CLEAR;i<=LE2D_OVER;++i){
        if(lt_fixture_make(i,&f))return 1;
        printf("%s{\"case\":%u,\"source_crc32\":%u,\"initial_crc32\":%u,\"expected_crc32\":%u}",
            i==LE2D_CLEAR?"":",",i,lt_crc32(f.source,LT_BO_BYTES),lt_crc32(f.initial,LT_BO_BYTES),lt_crc32(f.expected,LT_BO_BYTES));
    }
    puts("]}");
    return 0;
}
