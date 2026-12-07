/* SPDX-License-Identifier: MIT */
#include "decoded.h"
#include "linux/sync_file.h"
#include "linux/dma-buf.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "../csc-panel/golden.h"
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"FAIL line%d: %s\n",__LINE__,#x);return 1;}}while(0)
struct fake {
    unsigned calls,fail_at,hit,bad,submits,new_count,prep_count,fini_count,reads,closes,unmaps;
    int fd_live,fence_live,live[2],mapped[2],epoch[2];uint8_t *data[2];
    int submit_error,wait_error,fence_status,fence_invalid,clock_after_submit,clock_after_complete,completed;
    int bad_customer,feature_mutation,bad_handle,bad_offset,null_map,corrupt_target,corrupt_source;
    uint64_t now;
    unsigned producer_acquires,producer_releases,producer_reads;int producer_live,prime_imports,source_epoch;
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
    if(r[0].submit_offset!=188 || r[0].reloc_idx || r[0].reloc_offset!=0 || r[0].flags ||
       r[1].submit_offset!=196 || r[1].reloc_idx!=1 || r[1].reloc_offset!=64 || r[1].flags ||
       r[2].submit_offset!=204 || r[2].reloc_idx || r[2].reloc_offset!=2088960u || r[2].flags)return -EINVAL;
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
        if(at>=1 || a->size!=LP_BO_BYTES || a->flags!=(ETNA_BO_CACHED|ETNA_BO_FORCE_MMU) || a->handle)return bad(f);
        ++f->new_count;
        if(f->bad_handle==1){a->handle=0;return 0;}
        if(f->bad_handle==2 && at==1){a->handle=11;return 0;}
        f->data[at]=calloc(1,LP_BO_BYTES);if(!f->data[at])return -ENOMEM;
        f->live[at]=1;a->handle=11u+at;return 0;
    }
    if(op==DRM_IOCTL_PRIME_FD_TO_HANDLE){struct drm_prime_handle *a=arg;
        if(a->fd!=40 || a->flags || a->handle || !f->producer_live || !f->producer_reads || f->prime_imports)return bad(f);
        a->handle=12;f->live[1]=1;++f->prime_imports;return 0;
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
            uint32_t sx=1079u-y,sy=band+x;size_t yy=(size_t)sy*LP_SOURCE_PITCH+sx;
            size_t uv=2088960u+(size_t)(sy/2u)*LP_SOURCE_PITCH+(sx&~1u),dst=64u+(size_t)y*7680u+(size_t)(band+x)*4u;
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
        if(f->corrupt_source)f->data[1][0]^=1;
        if(f->fence_invalid==1)a->fence_fd=-1;
        else if(f->fence_invalid==2)a->fence_fd=7;
        else if(f->fence_invalid==3)a->fence_fd=40;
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

static struct ld_source descriptor(void)
{
    struct ld_source s={0};s.generation=1;s.fd=40;s.fd_bytes=4194304;s.memory_bytes=s.fd_bytes;
    s.offset[1]=2088960;s.storage_device=1;s.storage_inode=2;s.fourcc=LD_NV12;
    s.width=1080;s.height=1920;s.pitch[0]=s.pitch[1]=1088;s.plane_count=2;s.memory_count=1;
    s.crop_width=1080;s.crop_height=1920;s.dmabuf=s.producer_complete=s.lease_held=1;
    s.explicit_colorimetry=s.bt601_limited=s.progressive=s.square_pixels=s.linear_caps=1;return s;
}
static int acquire(void *u,struct ld_source *out)
{
    struct fake *f=u;uint32_t x,y;int e;f->producer_acquires++;f->producer_live=1;
    e=tick(f);if(e)return e;
    f->data[1]=malloc(4194304);if(!f->data[1])return -ENOMEM;memset(f->data[1],0x5a,4194304);
    for(y=0;y<1920u;++y)for(x=0;x<1080u;++x)f->data[1][y*1088u+x]=lp_byte(1,LP_Y_OFF+y*1088u+x);
    for(y=0;y<960u;++y)for(x=0;x<1080u;++x)f->data[1][2088960u+y*1088u+x]=lp_byte(1,LP_UV_OFF+y*1088u+x);
    *out=descriptor();return 0;
}
static int read_sync(void *u,int fd,uint64_t flags)
{
    struct fake *f=u;int e;
    if(fd!=40 || !f->producer_live || (flags!=DMA_BUF_SYNC_READ && flags!=(DMA_BUF_SYNC_END|DMA_BUF_SYNC_READ)))return bad(f);
    if(flags&DMA_BUF_SYNC_END){if(!f->source_epoch)return bad(f);f->source_epoch=0;return tick(f);}
    if(f->source_epoch)return bad(f);
    e=tick(f);if(e)return e;f->source_epoch=1;return 0;
}
static int snapshot(void *u,const struct ld_source *s,uint8_t *out,size_t bytes)
{
    struct fake *f=u;struct ld_read_result result;const struct ld_read_ops ops={f,read_sync};int e=tick(f);
    if(e)return e;
    if(!f->producer_live || ld_validate(s) || s->fd!=40 || !out || bytes!=LD_PACKED_BYTES ||
       (f->submits && !f->completed))return bad(f);
    e=ld_snapshot(s,f->data[1],4194304,out,bytes,&ops,&result);if(e)return e;
    ++f->producer_reads;return 0;
}
static int release(void *u)
{
    struct fake *f=u;int e;++f->producer_releases;
    if(!f->producer_live || f->source_epoch || (f->submits && !f->completed))return bad(f);
    f->producer_live=0;e=tick(f);return e;
}
static void setup(struct fake *f,struct ld_context *c,uint8_t *before,uint8_t *after,uint8_t *expected)
{
    struct lt_ops ops={f,open_render,close_fd,request,map,unmap,now_ns,wait_fd,NULL};
    struct ld_producer p={f,acquire,snapshot,release};memset(f,0,sizeof(*f));
    f->fence_status=1;f->now=1000000000u;ld_init(c,&ops,&p,before,after,expected);
}
static void destroy(struct fake *f){free(f->data[0]);free(f->data[1]);}
static int tests(struct lt_packet *packet,uint8_t *before,uint8_t *after,uint8_t *expected)
{
    struct fake f;struct ld_context c;struct ld_result r;unsigned total,calls;
    struct ld_source good=descriptor();CHECK(!ld_validate(&good));CHECK(ld_same_source(&good,&good));CHECK(!ld_same_source(NULL,&good));
    CHECK(ld_validate(NULL)==-ENOTSUP);
    for(unsigned i=0;i<27u;++i){struct ld_source s=good;
        switch(i){case 0:s.fd=-1;break;case 1:s.generation=0;break;case 2:s.fd_bytes=0;break;
        case 3:s.fd_bytes=LD_MAX_DMABUF_BYTES+1u;break;case 4:s.offset[1]=UINT64_MAX;break;
        case 5:s.offset[0]=64;break;case 6:s.pitch[1]=1080;break;case 7:s.width=1920;break;
        case 8:s.height=1080;break;case 9:s.modifier=1;break;case 10:s.fourcc=0;break;
        case 11:s.memory_count=2;break;case 12:s.plane_count=1;break;case 13:s.crop_x=1;break;
        case 14:s.crop_y=1;break;case 15:s.crop_width=1079;break;case 16:s.crop_height=1919;break;
        case 17:s.dmabuf=0;break;case 18:s.producer_complete=0;break;case 19:s.lease_held=0;break;
        case 20:s.explicit_colorimetry=0;break;case 21:s.bt601_limited=0;break;case 22:s.progressive=0;break;
        case 23:s.square_pixels=0;break;case 24:s.linear_caps=0;break;case 25:s.memory_offset=UINT64_MAX;break;
        default:s.memory_bytes=3133439;break;}
        CHECK(!ld_same_source(&s,&good));CHECK(ld_validate(&s)==-ENOTSUP);CHECK(ld_build(&s,12,11,packet)==-EINVAL && !packet->record.word_count);
    }
    CHECK(!ld_build(&good,12,11,packet));CHECK(!memcmp(packet->record.words,golden,sizeof(golden)));
    CHECK(packet->nr_bos==2 && packet->nr_relocs==3 && packet->relocs[0].reloc_offset==0 && packet->relocs[2].reloc_offset==2088960);
    CHECK(ld_build(&good,11,11,packet)==-EINVAL && !packet->nr_bos);
    {struct drm_etnaviv_gem_submit submit={0};
     CHECK(!ld_build(&good,12,11,packet));
     submit.pipe=2;submit.exec_state=ETNA_PIPE_2D;submit.nr_bos=2;submit.nr_relocs=3;
     submit.stream_size=LP_WORDS*4u;submit.stream=(uint64_t)(uintptr_t)packet->record.words;
     submit.bos=(uint64_t)(uintptr_t)packet->bos;submit.relocs=(uint64_t)(uintptr_t)packet->relocs;
     submit.flags=ETNA_SUBMIT_FENCE_FD_OUT;submit.fence_fd=-1;CHECK(!strict(&submit));
     for(unsigned i=0;i<LP_WORDS;++i){packet->record.words[i]^=1;CHECK(strict(&submit)==-EINVAL);packet->record.words[i]^=1;}
    }
    {struct ld_read_result result;struct ld_source src=good;struct ld_read_ops ops={&f,read_sync};
     setup(&f,&c,before,after,expected);CHECK(!acquire(&f,&src));
     calls=f.calls;CHECK(ld_snapshot(&src,f.data[1],4194304,f.data[1]+64,LD_PACKED_BYTES,&ops,&result)==-EINVAL && f.calls==calls);
     CHECK(ld_snapshot(&src,f.data[1],4194303,before,LD_PACKED_BYTES,&ops,&result)==-EINVAL && f.calls==calls);
     CHECK(ld_snapshot(&src,f.data[1],4194304,before,LD_PACKED_BYTES-1u,&ops,&result)==-EINVAL && f.calls==calls);
     f.fail_at=f.calls+1u;CHECK(ld_snapshot(&src,f.data[1],4194304,before,LD_PACKED_BYTES,&ops,&result)==-EIO && !result.starts && !result.ends);
     f.fail_at=f.calls+2u;CHECK(ld_snapshot(&src,f.data[1],4194304,before,LD_PACKED_BYTES,&ops,&result)==-EIO && result.starts==1 && result.ends==1 && !f.source_epoch);
     CHECK(!release(&f) && !f.bad);destroy(&f);
    }

    setup(&f,&c,before,after,expected);CHECK(!ld_execute(&c,packet,&r));total=f.calls;
    CHECK(!f.bad && f.submits==1 && f.new_count==1 && f.prime_imports==1 && f.producer_acquires==1 && f.producer_releases==1);
    CHECK(f.producer_reads==2 && r.source_reads==2 && r.state==LT_RETIRED && r.pixel_match && r.source_unchanged);
    CHECK(!r.error && !r.cleanup_error && r.bytes_compared==LP_BO_BYTES+LD_PACKED_BYTES && r.target_crc32==3052559025u);
    CHECK(!f.fd_live && !f.fence_live && !f.live[0] && !f.live[1] && f.prep_count==2 && f.fini_count==2);
    for(uint32_t i=0;i<LP_BO_BYTES;++i)if(expected[i]!=lp_byte(0,i)){CHECK(0);}
    destroy(&f);
    for(unsigned at=1;at<=total;++at){
        setup(&f,&c,before,after,expected);f.fail_at=at;
        CHECK(ld_execute(&c,packet,&r) && f.hit && !f.bad && f.submits<=1 && f.prep_count==f.fini_count);
        calls=f.calls;CHECK(ld_execute(&c,packet,&r)==-EALREADY && f.calls==calls);
        if(c.gpu.state==LT_QUARANTINED){
            CHECK(ld_cleanup(&c)==-EBUSY && !f.producer_releases && !f.closes && !f.unmaps && f.producer_live);
            CHECK(f.producer_reads==1 && !r.bytes_compared);
        }else CHECK(c.gpu.cleanup_called);
        destroy(&f);
    }
    for(unsigned i=0;i<11;++i){setup(&f,&c,before,after,expected);
        switch(i){case 0:f.submit_error=-ENOMEM;break;case 1:f.submit_error=-EINTR;break;
        case 2:f.fence_invalid=1;break;case 3:f.fence_invalid=2;break;case 4:f.fence_status=-EIO;break;
        case 5:f.fence_status=0;break;case 6:f.wait_error=-ETIMEDOUT;break;case 7:f.wait_error=-EINTR;break;
        case 8:f.wait_error=-ENODEV;break;case 9:f.clock_after_submit=1;break;default:f.fence_invalid=3;break;}
        CHECK(ld_execute(&c,packet,&r) && c.gpu.state==LT_QUARANTINED && !f.bad);
        CHECK(f.submits==1 && f.producer_reads==1 && !f.producer_releases && !f.closes && !f.unmaps);
        destroy(&f);
    }
    for(unsigned i=0;i<14u;++i){setup(&f,&c,before,after,expected);
        if(!i)f.bad_customer=1;else f.feature_mutation=(int)i;
        CHECK(ld_execute(&c,packet,&r)==-ENODEV && !f.producer_acquires && !f.new_count && !f.submits && !f.bad);
        destroy(&f);
    }
    for(unsigned i=0;i<4u;++i){setup(&f,&c,before,after,expected);
        if(i==0)f.corrupt_source=1;else if(i==1)f.corrupt_target=1;else if(i==2)f.corrupt_target=2;else f.clock_after_complete=1;
        CHECK(ld_execute(&c,packet,&r) && r.state==LT_FAILED && !f.bad && f.producer_releases==1);
        CHECK(!f.fd_live && !f.live[0] && !f.live[1] && !f.fence_live);
        destroy(&f);
    }
    return 0;
}
int main(int argc,char **argv)
{
    uint8_t *before=malloc(LD_PACKED_BYTES),*after=malloc(LD_PACKED_BYTES),*expected=malloc(LP_BO_BYTES);
    struct lt_packet *packet=calloc(1,sizeof(*packet));int e;
    if(!before || !after || !expected || !packet){free(before);free(after);free(expected);free(packet);return 2;}
    if(argc==2 && !strcmp(argv[1],"--reference-stdin")){
        e=fread(before,1,LD_PACKED_BYTES,stdin)!=LD_PACKED_BYTES || fgetc(stdin)!=EOF;
        if(!e)e=ld_reference(before,LD_PACKED_BYTES,expected,LP_BO_BYTES);
        if(!e)e=fwrite(expected,1,LP_BO_BYTES,stdout)!=LP_BO_BYTES;
        free(before);free(after);free(expected);free(packet);return e?2:0;
    }
    if(argc!=1){free(before);free(after);free(expected);free(packet);return 2;}
    e=tests(packet,before,after,expected);free(before);free(after);free(expected);free(packet);
    if(e)return e;
    printf("{\"pass\":true,\"assertions\":%u,\"device_execution\":false,\"producer_adapter_executed\":false}\n",checks);
    return 0;
}
