/* SPDX-License-Identifier: MIT */
#include "le2d_transport.h"
#include "linux/sync_file.h"
#include "mock.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include "linux/videodev2.h"
#include "linux/dma-buf.h"

struct fake {
    unsigned calls,fail_at,hit,submits,closes,unmaps,new_count,bad;
    int driver_bad,core_missing,duplicate_core,revision_bad,product_bad,feature_bad,pe20_bad;
    int submit_error,fence_invalid,fence_status,wait_error,pixel_corrupt,source_corrupt;
    int duplicate_handle,offset_bad,prep_intr,query_error,feature_wide,customer_bad,eco_bad,mutated_word;
    unsigned fail_read_fini_at,read_fini_count;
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

#include "rotation_words.h"
/* Strict fixed-packet fake; no new capabilities in the shared M0 mock. */
static int rotation_mock_execute(const struct le2d_record *r,struct mock_storage *stores,size_t n)
{
    uint32_t x,y;uint8_t *source=NULL,*target=NULL;size_t i;
    if(!r || !stores || n!=2 || r->word_count!=94 || r->reloc_count!=2 ||
       memcmp(r->words,rotation_words,sizeof(rotation_words)))return -EINVAL;
    if(r->relocs[0].word_index!=47 || r->relocs[0].access!=LE2D_READ || r->relocs[0].storage_id!=2 || r->relocs[0].generation!=1 || r->relocs[0].offset!=64 ||
       r->relocs[1].word_index!=49 || r->relocs[1].access!=(LE2D_READ|LE2D_WRITE) || r->relocs[1].storage_id!=1 || r->relocs[1].generation!=1 || r->relocs[1].offset!=64)return -EINVAL;
    for(i=0;i<n;++i){if(stores[i].generation!=1 || stores[i].size!=LT_BO_BYTES || !stores[i].data)return -EINVAL;
        if(stores[i].id==1)target=stores[i].data;
        else if(stores[i].id==2)source=stores[i].data;else return -EINVAL;}
    if(!source || !target || source==target)return -EINVAL;
    /* Mathematical CCW hypothesis, independent forward scatter. Not hardware
     * emulation or proof of the register's real silicon direction. */
    for(y=0;y<16;++y)for(x=0;x<8;++x)
        memcpy(target+64u+(size_t)(7u-x)*64u+(size_t)y*4u,
               source+64u+(size_t)y*32u+(size_t)x*4u,4);
    return 0;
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
    if(r.word_count==94){if(rotation_mock_execute(&r,stores,2))return bad(f);}
    else if(mock_execute(&r,stores,2))return bad(f);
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
        if(f->submits && ++f->read_fini_count==f->fail_read_fini_at)return -EBADMSG;
        f->prepped[i]=0;return 0;}
    if(op==DRM_IOCTL_ETNAVIV_GEM_SUBMIT)return f_submit(f,arg);
    if(op==DRM_IOCTL_GEM_CLOSE){struct drm_gem_close *a=arg;int i=idx(a->handle);
        if(i<0 || !f->live[i] || a->pad)return bad(f);
        f->live[i]=0;return 0;}
    return bad(f);
}
static void setup(struct fake *f,struct lt_context *c)
{
    struct lt_ops ops={f,f_open,f_close,f_request,f_map,f_unmap,f_now,f_wait,NULL};
    memset(f,0,sizeof(*f));f->now=1000000000u;f->fence_status=1;lt_init(c,&ops);
}
struct prime_fake {
    struct fake b;
    int owner_fd,owner_handle,owner_map,export_fd,import_handle,owner_ready;
    int role,backing,owner_stale,owner_read_fini_error,fence_validated;
    int owner_identity_bad,owner_mutated_word,export_bad,import_bad,wrong_backing,fence_alias;
    unsigned consumer_news,producer_news,exports,imports,consumer_source_writes;
    uint8_t owner_data[LT_BO_BYTES];
};
static void pf_alive(struct prime_fake *p)
{p->b.live[p->backing]=p->owner_handle || p->export_fd || p->import_handle;}
static int pf_open(void *u,const char *path)
{
    struct prime_fake *p=u;
    if(!p->b.fd_live)return f_open(&p->b,path);
    if(fail(&p->b))return -EIO;
    if(strcmp(path,"/dev/dri/renderD128") || p->owner_fd)return bad(&p->b);
    p->owner_fd=1;return 8;
}
static int pf_close(void *u,int fd)
{
    struct prime_fake *p=u;int e;
    if(fd==7){e=f_close(&p->b,fd);p->import_handle=0;pf_alive(p);return e;}
    if(fd==9)return f_close(&p->b,fd);
    e=fail(&p->b);++p->b.closes;
    if(fd==8 && p->owner_fd){p->owner_fd=0;p->owner_handle=0;pf_alive(p);return e;}
    if(fd==10 && p->export_fd){p->export_fd=0;pf_alive(p);return e;}
    return bad(&p->b);
}
static int pf_map(void *u,int fd,uint64_t off,size_t n,void **out)
{
    struct prime_fake *p=u;
    if(fd==7){if(off==(uint64_t)(p->backing+1)*4096u && !p->import_handle)return bad(&p->b);return f_map(&p->b,fd,off,n,out);}
    *out=NULL;if(fail(&p->b))return -EIO;
    if(fd!=8 || !p->owner_fd || !p->owner_handle || p->owner_map || off!=0x3000u || n!=LT_BO_BYTES)return bad(&p->b);
    p->owner_map=1;*out=p->owner_data;return 0;
}
static int pf_unmap(void *u,void *map,size_t n)
{
    struct prime_fake *p=u;
    if(map!=p->owner_data)return f_unmap(&p->b,map,n);
    ++p->b.unmaps;if(fail(&p->b))return -EIO;
    if(!p->owner_map || n!=LT_BO_BYTES)return bad(&p->b);
    p->owner_map=0;return 0;
}
static int pf_now(void *u,uint64_t *now)
{return f_now(&((struct prime_fake *)u)->b,now);}
static int pf_wait(void *u,int fd,uint64_t deadline)
{return f_wait(&((struct prime_fake *)u)->b,fd,deadline);}
static int pf_request(void *u,int fd,unsigned long op,void *arg)
{
    struct prime_fake *p=u;struct fake *f=&p->b;int e;
    if(fd==8 && p->owner_fd){
        if(op==DRM_IOCTL_VERSION || op==DRM_IOCTL_ETNAVIV_GET_PARAM){
            e=f_request(f,7,op,arg);
            if(!e && p->owner_identity_bad && op==DRM_IOCTL_ETNAVIV_GET_PARAM){
                struct drm_etnaviv_param *a=arg;if(a->param==ETNAVIV_PARAM_GPU_CUSTOMER_ID)a->value=0x204u;}
            if(!e && p->owner_mutated_word && op==DRM_IOCTL_ETNAVIV_GET_PARAM){
                struct drm_etnaviv_param *a=arg;
                if(a->param==ETNAVIV_PARAM_GPU_FEATURES_0+(uint32_t)p->owner_mutated_word-1u)a->value^=1u;}
            return e;
        }
        if(op==DRM_IOCTL_ETNAVIV_GEM_NEW){struct drm_etnaviv_gem_new *a=arg;
            e=f_request(f,7,op,arg);if(e)return e;
            if(a->handle!=(uint32_t)(11+p->backing))return bad(f);
            a->handle=11;p->owner_handle=1;++p->producer_news;return 0;
        }
        if(op==DRM_IOCTL_ETNAVIV_GEM_INFO){struct drm_etnaviv_gem_info *a=arg,copy=*a;
            if(!p->owner_handle || a->handle!=11u)return bad(f);
            copy.handle=(uint32_t)(11+p->backing);e=f_request(f,7,op,&copy);if(!e)a->offset=0x3000u+(copy.offset%4096u);return e;
        }
        if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_FINI)++f->fini_attempts;
        e=fail(f);if(e)return e;
        if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_PREP){struct drm_etnaviv_gem_cpu_prep *a=arg;
            if(!p->owner_handle || !p->owner_map || a->handle!=11u ||
               (a->op!=ETNA_PREP_WRITE && a->op!=ETNA_PREP_READ) || f->prepped[p->backing] || a->timeout.tv_sec<0 || a->timeout.tv_nsec<0 || a->timeout.tv_nsec>=1000000000 || (uint64_t)a->timeout.tv_sec*1000000000u+(uint64_t)a->timeout.tv_nsec<f->now)return bad(f);
            if(a->op==ETNA_PREP_READ){
                if(p->role!=2 || !p->fence_validated)return bad(f);
                if(!p->owner_stale)memcpy(p->owner_data,f->data[p->backing],LT_BO_BYTES);
            }else if(f->submits)return bad(f);
            f->prepped[p->backing]=(int)a->op;++f->prep_total;return 0;
        }
        if(op==DRM_IOCTL_ETNAVIV_GEM_CPU_FINI){struct drm_etnaviv_gem_cpu_fini *a=arg;
            if(!f->prepped[p->backing] || a->handle!=11u || a->flags)return bad(f);
            if(f->prepped[p->backing]==ETNA_PREP_WRITE){
                memcpy(f->data[p->backing],p->owner_data,LT_BO_BYTES);p->owner_ready=1;
            }else if(p->owner_read_fini_error)return -EBADMSG;
            f->prepped[p->backing]=0;return 0;
        }
        if(op==DRM_IOCTL_PRIME_HANDLE_TO_FD){struct drm_prime_handle *a=arg;
            if(a->handle!=11u || a->flags!=(0x80000u|2u) || a->fd!=-1 || !p->owner_ready || p->export_fd)return bad(f);
            ++p->exports;
            if(p->export_bad){a->fd=p->export_bad==1?-1:p->export_bad==2?7:8;return 0;}
            a->fd=10;p->export_fd=1;return 0;
        }
        if(op==DRM_IOCTL_GEM_CLOSE){struct drm_gem_close *a=arg;
            if(a->handle!=11u || a->pad || !p->owner_handle)return bad(f);
            p->owner_handle=0;pf_alive(p);return 0;
        }
        return bad(f);
    }
    if(fd==7 && op==DRM_IOCTL_PRIME_FD_TO_HANDLE){struct drm_prime_handle *a=arg;
        e=fail(f);if(e)return e;
        if(!p->export_fd || a->fd!=10 || a->flags || a->handle || p->import_handle)return bad(f);
        ++p->imports;
        if(p->import_bad){a->handle=p->import_bad==1?0u:11u;return 0;}
        a->handle=(uint32_t)(11+p->backing);p->import_handle=1;
        if(p->wrong_backing)memset(f->data[p->backing],0,LT_BO_BYTES);
        return 0;
    }
    if(fd==7 && op==DRM_IOCTL_ETNAVIV_GEM_NEW){
        if(p->consumer_news)return bad(f);
        ++p->consumer_news;return f_request(f,fd,op,arg);
    }
    if(fd==7 && op==DRM_IOCTL_GEM_CLOSE && ((struct drm_gem_close *)arg)->handle==(uint32_t)(11+p->backing)){
        e=fail(f);if(e)return e;
        if(!p->import_handle || ((struct drm_gem_close *)arg)->pad)return bad(f);
        p->import_handle=0;pf_alive(p);return 0;
    }
    if(fd==7 && op==DRM_IOCTL_ETNAVIV_GEM_CPU_PREP){struct drm_etnaviv_gem_cpu_prep *a=arg;
        if(a->handle==(uint32_t)(11+p->backing) && a->op==ETNA_PREP_WRITE){++p->consumer_source_writes;return bad(f);}
    }
    if(fd==7 && op==DRM_IOCTL_ETNAVIV_GEM_SUBMIT){
        if(((struct drm_etnaviv_gem_submit *)arg)->stream_size!=78u*4u)return bad(f);
        if(!p->owner_fd || !p->owner_handle || !p->export_fd || !p->import_handle || !p->owner_ready || p->consumer_news!=1 || p->producer_news!=1 || p->consumer_source_writes)return bad(f);
        e=f_request(f,fd,op,arg);
        if(!e && p->fence_alias)((struct drm_etnaviv_gem_submit *)arg)->fence_fd=p->fence_alias==1?8:10;
        return e;
    }
    e=f_request(f,fd,op,arg);
    if(!e && op==SYNC_IOC_FILE_INFO && ((struct sync_file_info *)arg)->status==1)p->fence_validated=1;
    return e;
}
static void prime_setup(struct prime_fake *p,struct lt_context *c)
{
    struct lt_ops ops={p,pf_open,pf_close,pf_request,pf_map,pf_unmap,pf_now,pf_wait,NULL};
    memset(p,0,sizeof(*p));p->role=1;p->backing=1;p->b.now=1000000000u;p->b.fence_status=1;lt_init(c,&ops);
}
static void prime_setup_destination(struct prime_fake *p,struct lt_context *c)
{prime_setup(p,c);p->role=2;p->backing=0;}
static int prime_qualification(void)
{
    struct prime_fake p;struct lt_context c;struct lt_result r;unsigned total,at,i;
    char json[LT_RESULT_JSON_BYTES];int e;
    prime_setup(&p,&c);CHECK(!lt_execute_prime_copy_source(&c,"/dev/dri/renderD128",500,&r));
    CHECK(r.state==LT_RETIRED && !r.error && !r.cleanup_error && r.pixel_match && r.bytes_compared==8192);
    CHECK(r.crc32[0]==442182194u && r.crc32[1]==2044969099u && r.fence_checked && r.fence_status==1);
    CHECK(c.prime_exports==1 && c.prime_imports==1 && c.producer_initialized==1);
    CHECK(p.consumer_news==1 && p.producer_news==1 && p.exports==1 && p.imports==1 && !p.consumer_source_writes);
    CHECK(p.b.submits==1 && p.b.prep_total==4 && p.b.fini_attempts==4 && !p.b.bad);
    CHECK(!p.owner_fd && !p.owner_handle && !p.owner_map && !p.export_fd && !p.import_handle && !p.b.fd_live && !p.b.fence_live && !p.b.live[0] && !p.b.live[1]);
    CHECK(!lt_prime_result_json(json,sizeof(json),&c,&r));
    CHECK(strstr(json,"\"prime_scope\":\"same-device-cross-client-source\"") && strstr(json,"\"prime_exports\":1"));
    CHECK(lt_prime_result_json(json,16,&c,&r)==-ENOSPC);
    total=p.b.calls;CHECK(total>70 && total<200);
    for(at=1;at<=total;++at){unsigned calls;
        prime_setup(&p,&c);p.b.fail_at=at;e=lt_execute_prime_copy_source(&c,"/dev/dri/renderD128",500,&r);
        CHECK(e && p.b.hit && !p.b.bad && p.b.submits<=1 && !p.consumer_source_writes);
        CHECK(p.b.prep_total==p.b.fini_attempts);
        calls=p.b.calls;CHECK(lt_execute_prime_copy_source(&c,"/dev/dri/renderD128",500,&r)!=0 && p.b.calls==calls);
        if(c.state==LT_QUARANTINED){
            CHECK(lt_cleanup(&c)==-EBUSY && p.b.calls==calls);
            CHECK(p.owner_fd && p.owner_handle && p.owner_map && p.export_fd && p.import_handle && p.b.fd_live && p.b.mapped[0] && p.b.mapped[1]);
        }else CHECK(!p.owner_fd && !p.owner_handle && !p.export_fd && !p.import_handle && !p.b.fd_live && !p.b.live[0] && !p.b.live[1]);
    }
    for(i=0;i<11;++i){prime_setup(&p,&c);
        switch(i){case 0:p.b.submit_error=-ENOMEM;break;case 1:p.b.submit_error=-EINTR;break;
        case 2:p.b.fence_invalid=1;break;case 3:p.b.fence_invalid=2;break;
        case 4:p.b.fence_status=-EIO;break;case 5:p.b.fence_status=0;break;
        case 6:p.b.wait_error=-ETIMEDOUT;break;case 7:p.b.wait_error=-EINTR;break;
        case 8:p.b.wait_error=-ENODEV;break;case 9:p.fence_alias=1;break;default:p.fence_alias=2;break;}
        CHECK(lt_execute_prime_copy_source(&c,"/dev/dri/renderD128",500,&r)!=0);
        CHECK(c.state==LT_QUARANTINED && p.b.submits==1 && !p.b.closes && !p.b.unmaps && !p.b.bad);
        CHECK(p.owner_fd && p.owner_handle && p.owner_map && p.export_fd && p.import_handle && p.b.fd_live && p.b.mapped[0] && p.b.mapped[1]);
        CHECK(lt_cleanup(&c)==-EBUSY && !p.b.closes && !p.b.unmaps);
    }
    for(i=0;i<6;++i){prime_setup(&p,&c);
        if(i<3)p.export_bad=(int)i+1;else if(i<5)p.import_bad=(int)i-2;else p.owner_identity_bad=1;
        CHECK(lt_execute_prime_copy_source(&c,"/dev/dri/renderD128",500,&r)!=0);
        CHECK(!p.b.submits && !p.b.bad && !p.owner_fd && !p.export_fd && !p.import_handle && !p.b.fd_live);
    }
    for(i=1;i<=13;++i){prime_setup(&p,&c);p.owner_mutated_word=(int)i;
        CHECK(lt_execute_prime_copy_source(&c,"/dev/dri/renderD128",500,&r)==-ENODEV);
        CHECK(!p.producer_news && !p.exports && !p.imports && !p.b.submits && !p.b.bad && !p.owner_fd && !p.b.fd_live);
    }
    prime_setup(&p,&c);CHECK(lt_execute_prime_copy_source(&c,"/dev/dri/renderD128",0,&r)==-EINVAL && !p.b.calls && c.state==LT_FAILED);
    CHECK(lt_execute_prime_copy_source(&c,"/dev/dri/renderD128",500,&r)==-EALREADY && !p.b.calls);
    prime_setup(&p,&c);c.prime_role=1;
    CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r)==-EINVAL && !p.b.calls);
    prime_setup(&p,&c);p.wrong_backing=1;
    CHECK(lt_execute_prime_copy_source(&c,"/dev/dri/renderD128",500,&r)==-EBADMSG && !r.pixel_match && r.bo_match[1]==0);
    return 0;
}
static int prime_destination_qualification(void)
{
    struct prime_fake p;struct lt_context c;struct lt_result r;unsigned total,at,i;
    char json[LT_PRIME_RESULT_JSON_BYTES];int e;
    prime_setup_destination(&p,&c);CHECK(!lt_execute_prime_copy_destination(&c,"/dev/dri/renderD128",500,&r));
    CHECK(r.state==LT_RETIRED && !r.error && !r.cleanup_error && r.pixel_match && r.bytes_compared==8192);
    CHECK(r.crc32[0]==442182194u && r.crc32[1]==2044969099u && r.fence_checked && r.fence_status==1);
    CHECK(c.prime_exports==1 && c.prime_imports==1 && c.producer_initialized==1);
    CHECK(p.consumer_news==1 && p.producer_news==1 && p.exports==1 && p.imports==1 && !p.consumer_source_writes);
    CHECK(p.b.submits==1 && p.b.prep_total==5 && p.b.fini_attempts==5 && !p.b.bad);
    CHECK(!p.owner_fd && !p.owner_handle && !p.owner_map && !p.export_fd && !p.import_handle && !p.b.fd_live && !p.b.fence_live && !p.b.live[0] && !p.b.live[1]);
    CHECK(c.producer_readback_bytes==4096 && c.producer_match==1 && c.producer_crc32==442182194u && !c.producer_fini_error);
    CHECK(!memcmp(c.producer_actual,r.actual[0],4096));
    CHECK(!lt_prime_result_json(json,sizeof(json),&c,&r));
    CHECK(strstr(json,"\"prime_scope\":\"same-device-cross-client-destination\"") && strstr(json,"\"prime_exports\":1"));
    CHECK(lt_prime_result_json(json,16,&c,&r)==-ENOSPC);
    {
        char small[20002];uint32_t saved=c.producer_readback_bytes;
        memset(small,0x5a,sizeof(small));
        CHECK(lt_prime_result_json(small+1,20000,&c,&r)==-ENOSPC);
        CHECK(small[0]==0x5a && small[20001]==0x5a && small[1]=='\0');
        c.producer_readback_bytes=4097;CHECK(lt_prime_result_json(json,sizeof(json),&c,&r)==-EINVAL);
        c.producer_readback_bytes=saved;c.producer_match=-1;CHECK(lt_prime_result_json(json,sizeof(json),&c,&r)==-EINVAL);
        c.producer_match=1;r.fence_checked=0;CHECK(lt_prime_result_json(json,sizeof(json),&c,&r)==-EINVAL);
        r.fence_checked=1;c.prime_role=1;CHECK(lt_prime_result_json(json,sizeof(json),&c,&r)==-EINVAL);
        c.prime_role=2;
    }
    total=p.b.calls;CHECK(total>70 && total<200);
    for(at=1;at<=total;++at){unsigned calls;
        prime_setup_destination(&p,&c);p.b.fail_at=at;e=lt_execute_prime_copy_destination(&c,"/dev/dri/renderD128",500,&r);
        CHECK(e && p.b.hit && !p.b.bad && p.b.submits<=1 && !p.consumer_source_writes);
        CHECK(p.b.prep_total==p.b.fini_attempts);
        calls=p.b.calls;CHECK(lt_execute_prime_copy_destination(&c,"/dev/dri/renderD128",500,&r)!=0 && p.b.calls==calls);
        if(c.state==LT_QUARANTINED){
            CHECK(lt_cleanup(&c)==-EBUSY && p.b.calls==calls);
            CHECK(p.owner_fd && p.owner_handle && p.owner_map && p.export_fd && p.import_handle && p.b.fd_live && p.b.mapped[0] && p.b.mapped[1]);
        }else CHECK(!p.owner_fd && !p.owner_handle && !p.export_fd && !p.import_handle && !p.b.fd_live && !p.b.live[0] && !p.b.live[1]);
    }
    for(i=0;i<11;++i){prime_setup_destination(&p,&c);
        switch(i){case 0:p.b.submit_error=-ENOMEM;break;case 1:p.b.submit_error=-EINTR;break;
        case 2:p.b.fence_invalid=1;break;case 3:p.b.fence_invalid=2;break;
        case 4:p.b.fence_status=-EIO;break;case 5:p.b.fence_status=0;break;
        case 6:p.b.wait_error=-ETIMEDOUT;break;case 7:p.b.wait_error=-EINTR;break;
        case 8:p.b.wait_error=-ENODEV;break;case 9:p.fence_alias=1;break;default:p.fence_alias=2;break;}
        CHECK(lt_execute_prime_copy_destination(&c,"/dev/dri/renderD128",500,&r)!=0);
        CHECK(c.state==LT_QUARANTINED && p.b.submits==1 && !p.b.closes && !p.b.unmaps && !p.b.bad);
        CHECK(p.owner_fd && p.owner_handle && p.owner_map && p.export_fd && p.import_handle && p.b.fd_live && p.b.mapped[0] && p.b.mapped[1]);
        CHECK(lt_cleanup(&c)==-EBUSY && !p.b.closes && !p.b.unmaps);
    }
    for(i=0;i<5;++i){prime_setup_destination(&p,&c);
        if(i<3)p.export_bad=(int)i+1;else if(i==3)p.import_bad=1;else p.owner_identity_bad=1;
        CHECK(lt_execute_prime_copy_destination(&c,"/dev/dri/renderD128",500,&r)!=0);
        CHECK(!p.b.submits && !p.b.bad && !p.owner_fd && !p.export_fd && !p.import_handle && !p.b.fd_live);
    }
    for(i=1;i<=13;++i){prime_setup_destination(&p,&c);p.owner_mutated_word=(int)i;
        CHECK(lt_execute_prime_copy_destination(&c,"/dev/dri/renderD128",500,&r)==-ENODEV);
        CHECK(!p.producer_news && !p.exports && !p.imports && !p.b.submits && !p.b.bad && !p.owner_fd && !p.b.fd_live);
    }
    prime_setup_destination(&p,&c);CHECK(lt_execute_prime_copy_destination(&c,"/dev/dri/renderD128",0,&r)==-EINVAL && !p.b.calls && c.state==LT_FAILED);
    CHECK(lt_execute_prime_copy_destination(&c,"/dev/dri/renderD128",500,&r)==-EALREADY && !p.b.calls);
    prime_setup_destination(&p,&c);c.prime_role=2;
    CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r)==-EINVAL && !p.b.calls);
    prime_setup_destination(&p,&c);p.wrong_backing=1;
    CHECK(lt_execute_prime_copy_destination(&c,"/dev/dri/renderD128",500,&r)==-EBADMSG && !r.pixel_match && r.bo_match[0]==0);
    prime_setup_destination(&p,&c);p.owner_stale=1;
    CHECK(lt_execute_prime_copy_destination(&c,"/dev/dri/renderD128",500,&r)==-EBADMSG);
    CHECK(r.bo_match[0]==1 && r.bo_match[1]==1 && c.producer_match==0 && c.producer_crc32==3713501591u && r.comparison_failed && !p.b.bad);
    prime_setup_destination(&p,&c);p.owner_read_fini_error=1;
    CHECK(lt_execute_prime_copy_destination(&c,"/dev/dri/renderD128",500,&r)==-EBADMSG);
    CHECK(c.producer_match==1 && c.producer_fini_error==-EBADMSG && r.state==LT_FAILED && !p.b.bad && !p.owner_fd);
    prime_setup_destination(&p,&c);p.b.duplicate_handle=1;
    CHECK(lt_execute_prime_copy_destination(&c,"/dev/dri/renderD128",500,&r)!=0 && !p.b.submits && !p.b.bad);
    return 0;
}
static int emit_prime_json(void)
{
    struct prime_fake p;struct lt_context c;struct lt_result r;char out[LT_RESULT_JSON_BYTES];
    prime_setup(&p,&c);
    if(lt_execute_prime_copy_source(&c,"/dev/dri/renderD128",500,&r) || lt_prime_result_json(out,sizeof(out),&c,&r))return 1;
    fputs(out,stdout);return 0;
}

static int emit_prime_destination_json(void)
{
    struct prime_fake p;struct lt_context c;struct lt_result r;char out[LT_PRIME_RESULT_JSON_BYTES];
    prime_setup_destination(&p,&c);
    if(lt_execute_prime_copy_destination(&c,"/dev/dri/renderD128",500,&r) || lt_prime_result_json(out,sizeof(out),&c,&r))return 1;
    fputs(out,stdout);return 0;
}

struct foreign_fake {
    struct prime_fake p;
    int allocated,write_active,read_active,read_stale;
    int bad_cap,bad_format,bad_buffers,bad_plane;
    unsigned formats,allocations,expbufs,write_starts,write_ends,read_starts,read_ends;
    uint8_t importer_data[LT_BO_BYTES];
};
static void ff_alive(struct foreign_fake *f)
{f->p.b.live[1]=f->allocated || f->p.export_fd || f->p.import_handle;}
static int ff_open(void *u,const char *path)
{return pf_open(&((struct foreign_fake *)u)->p,path);}
static int ff_open_vpu(void *u,const char *path)
{
    struct foreign_fake *f=u;if(fail(&f->p.b))return -EIO;
    if(strcmp(path,"/dev/video1") || !f->p.b.fd_live || f->p.owner_fd)return bad(&f->p.b);
    f->p.owner_fd=1;return 8;
}
static int ff_close(void *u,int fd)
{
    struct foreign_fake *f=u;int e;
    if(fd==8)f->allocated=0;
    e=pf_close(&f->p,fd);ff_alive(f);return e;
}
static int ff_map(void *u,int fd,uint64_t off,size_t n,void **out)
{
    struct foreign_fake *f=u;int e;
    if(fd==10){*out=NULL;if(fail(&f->p.b))return -EIO;
        if(!f->allocated || !f->p.export_fd || f->p.owner_map || off || n!=LT_BO_BYTES)return bad(&f->p.b);
        f->p.owner_map=1;*out=f->p.owner_data;return 0;}
    e=pf_map(&f->p,fd,off,n,out);
    if(!e && fd==7 && off==0x2000u)*out=f->importer_data;
    return e;
}
static int ff_unmap(void *u,void *map,size_t n)
{
    struct foreign_fake *f=u;
    if(map==f->importer_data)return f_unmap(&f->p.b,f->p.b.data[1],n);
    return pf_unmap(&f->p,map,n);
}
static int ff_now(void *u,uint64_t *now)
{return pf_now(&((struct foreign_fake *)u)->p,now);}
static int ff_wait(void *u,int fd,uint64_t deadline)
{return pf_wait(&((struct foreign_fake *)u)->p,fd,deadline);}
static int ff_request(void *u,int fd,unsigned long op,void *arg)
{
    struct foreign_fake *f=u;struct prime_fake *p=&f->p;int e;
    if(fd==8 && p->owner_fd){
        e=fail(&p->b);if(e)return e;
        if(op==VIDIOC_QUERYCAP){struct v4l2_capability *a=arg;
            memcpy(a->driver,f->bad_cap==1?"wrong-vpu":"hantro-vpu",10);
            memcpy(a->card,"nxp,imx8mm-vpu-g1-dec",21);memcpy(a->bus_info,"platform:38300000.video-codec",29);
            a->version=(6u<<16)|(18u<<8)|60u;a->capabilities=V4L2_CAP_DEVICE_CAPS;a->device_caps=V4L2_CAP_STREAMING|V4L2_CAP_VIDEO_M2M_MPLANE;
            if(f->bad_cap==2)a->device_caps=0;
            if(f->bad_cap==3)a->version=0;
            return 0;
        }
        if(op==VIDIOC_S_FMT){struct v4l2_format *a=arg;struct v4l2_pix_format_mplane *m=&a->fmt.pix_mp;
            if(f->formats>=2 || a->type!=(f->formats?V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) || m->pixelformat!=(f->formats?V4L2_PIX_FMT_NV12:V4L2_PIX_FMT_H264_SLICE) || m->width!=64 || m->height!=64 || m->field!=V4L2_FIELD_NONE)return bad(&p->b);
            ++f->formats;m->num_planes=1;m->plane_fmt[0].bytesperline=f->formats==1?0u:64u;m->plane_fmt[0].sizeimage=f->formats==1?8192u:7200u;
            if(f->bad_format==1)m->width=48;
            if(f->bad_format==2)m->num_planes=2;
            if(f->formats==2 && f->bad_format==3)m->plane_fmt[0].bytesperline=128;
            if(f->formats==2 && f->bad_format==4)m->plane_fmt[0].sizeimage=3456;
            if(f->formats==2 && f->bad_format==5)m->plane_fmt[0].sizeimage=6144;
            if(f->formats==2 && f->bad_format==6)m->plane_fmt[0].sizeimage=7201;
            if(f->formats==2 && f->bad_format==7)m->field=V4L2_FIELD_INTERLACED;
            return 0;
        }
        if(op==VIDIOC_REQBUFS){struct v4l2_requestbuffers *a=arg;
            if(f->formats!=2 || f->allocated || a->count!=1 || a->type!=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE || a->memory!=V4L2_MEMORY_MMAP)return bad(&p->b);
            f->allocated=1;++f->allocations;ff_alive(f);if(f->bad_buffers==1)a->count=2;
            if(f->bad_buffers==2)a->flags=V4L2_MEMORY_FLAG_NON_COHERENT;
            return 0;
        }
        if(op==VIDIOC_QUERYBUF){struct v4l2_buffer *a=arg;
            if(!f->allocated || a->type!=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE || a->memory!=V4L2_MEMORY_MMAP || a->index || a->length!=VIDEO_MAX_PLANES || !a->m.planes)return bad(&p->b);
            a->length=1;a->m.planes[0].length=7200;
            if(f->bad_plane==1)a->m.planes[0].length=1024;
            if(f->bad_plane==2)a->m.planes[0].length=LT_MAX_BYTES+1u;
            if(f->bad_plane==3)a->m.planes[0].data_offset=1;
            if(f->bad_plane==4)a->m.planes[0].bytesused=1;
            if(f->bad_plane==5)a->flags=V4L2_BUF_FLAG_QUEUED;
            if(f->bad_plane==6)a->m.planes[0].length=16384;
            if(f->bad_plane==7)a->m.planes[0].length=6144;
            if(f->bad_plane==8)a->m.planes[0].length=8192;
            return 0;
        }
        if(op==VIDIOC_EXPBUF){struct v4l2_exportbuffer *a=arg;
            if(!f->allocated || a->type!=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE || a->index || a->plane || a->fd!=-1 || a->flags!=(0x80000u|2u) || p->export_fd)return bad(&p->b);
            ++f->expbufs;
            if(p->export_bad){a->fd=p->export_bad==1?-1:p->export_bad==2?7:8;return 0;}
            a->fd=10;p->export_fd=1;return 0;
        }
        return bad(&p->b); /* Includes QBUF/STREAMON/STREAMOFF: never offered. */
    }
    if(fd==10 && op==DMA_BUF_IOCTL_SYNC){struct dma_buf_sync *a=arg;
        e=fail(&p->b);if(e)return e;
        if(!p->export_fd || !p->owner_map)return bad(&p->b);
        if(a->flags==(DMA_BUF_SYNC_START|DMA_BUF_SYNC_WRITE)){
            if(f->write_active || p->owner_ready || p->b.submits)return bad(&p->b);
            f->write_active=1;++f->write_starts;return 0;
        }
        if(a->flags==(DMA_BUF_SYNC_END|DMA_BUF_SYNC_WRITE)){
            if(!f->write_active)return bad(&p->b);
            memcpy(p->b.data[1],p->owner_data,LT_BO_BYTES);f->write_active=0;p->owner_ready=1;++f->write_ends;return 0;
        }
        if(a->flags==(DMA_BUF_SYNC_START|DMA_BUF_SYNC_READ)){
            if(f->read_active || !p->fence_validated || p->b.prepped[1]!=ETNA_PREP_READ)return bad(&p->b);
            if(!f->read_stale)memcpy(f->importer_data,p->b.data[1],LT_BO_BYTES);
            f->read_active=1;++f->read_starts;return 0;
        }
        if(a->flags==(DMA_BUF_SYNC_END|DMA_BUF_SYNC_READ)){
            if(!f->read_active)return bad(&p->b);
            f->read_active=0;++f->read_ends;return 0;
        }
        return bad(&p->b);
    }
    if(fd==7 && op==DRM_IOCTL_ETNAVIV_GEM_SUBMIT){
        if(!p->owner_fd || !f->allocated || !p->export_fd || !p->import_handle || !p->owner_ready ||
           p->consumer_news!=1 || p->producer_news || p->consumer_source_writes || f->write_active || f->write_ends!=1 ||
           ((struct drm_etnaviv_gem_submit *)arg)->stream_size!=78u*4u)return bad(&p->b);
        e=f_request(&p->b,fd,op,arg);
        if(!e && p->fence_alias)((struct drm_etnaviv_gem_submit *)arg)->fence_fd=p->fence_alias==1?8:10;
        return e;
    }
    return pf_request(p,fd,op,arg);
}
static void foreign_setup(struct foreign_fake *f,struct lt_context *c)
{
    struct lt_ops ops={f,ff_open,ff_close,ff_request,ff_map,ff_unmap,ff_now,ff_wait,ff_open_vpu};
    memset(f,0,sizeof(*f));f->p.role=3;f->p.backing=1;f->p.b.now=1000000000u;f->p.b.fence_status=1;
    lt_init(c,&ops);
}
static int foreign_qualification(void)
{
    struct foreign_fake f;struct lt_context c;struct lt_result r;unsigned total,at,i;
    char out[LT_PRIME_RESULT_JSON_BYTES];
    foreign_setup(&f,&c);CHECK(!lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r));
    CHECK(r.state==LT_RETIRED && !r.error && !r.cleanup_error && r.pixel_match && r.bytes_compared==8192);
    CHECK(r.crc32[0]==442182194u && r.crc32[1]==2044969099u && r.fence_checked && r.fence_status==1);
    CHECK(c.prime_exports==1 && c.prime_imports==1 && c.producer_initialized==1);
    CHECK(c.foreign_width==64 && c.foreign_height==64 && c.foreign_pitch==64 && c.foreign_sizeimage==7200 && c.foreign_plane_bytes==7200 && c.foreign_buffers==1);
    CHECK(c.foreign_write_start==1 && c.foreign_write_end==1 && c.foreign_read_start==1 && c.foreign_read_end==1 && !c.foreign_sync_error);
    CHECK(f.p.b.submits==1 && f.p.b.prep_total==3 && f.p.b.fini_attempts==3 && !f.p.b.bad);
    CHECK(f.p.consumer_news==1 && !f.p.producer_news && f.allocations==1 && f.expbufs==1 && !f.p.consumer_source_writes);
    CHECK(!f.allocated && !f.p.owner_fd && !f.p.owner_map && !f.p.export_fd && !f.p.import_handle && !f.p.b.fd_live && !f.p.b.fence_live);
    CHECK(!lt_prime_result_json(out,sizeof(out),&c,&r));
    CHECK(strstr(out,"foreign-v4l2-unqueued-source") && strstr(out,"\"decoder_started\":false"));
    total=f.p.b.calls;CHECK(total>60 && total<170);
    for(at=1;at<=total;++at){int e;unsigned calls;
        foreign_setup(&f,&c);f.p.b.fail_at=at;e=lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r);
        CHECK(e && f.p.b.hit && !f.p.b.bad && f.p.b.submits<=1 && !f.p.consumer_source_writes);
        CHECK(!lt_prime_result_json(out,sizeof(out),&c,&r));
        CHECK(f.p.b.prep_total==f.p.b.fini_attempts);
        calls=f.p.b.calls;CHECK(lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r)!=0 && f.p.b.calls==calls);
        if(c.state==LT_QUARANTINED){
            CHECK(lt_cleanup(&c)==-EBUSY && f.p.b.calls==calls);
            CHECK(f.allocated && f.p.owner_fd && f.p.owner_map && f.p.export_fd && f.p.import_handle && f.p.b.fd_live && f.p.b.mapped[0] && f.p.b.mapped[1]);
        }else CHECK(!f.allocated && !f.p.owner_fd && !f.p.export_fd && !f.p.import_handle && !f.p.b.fd_live);
    }
    for(i=0;i<11;++i){foreign_setup(&f,&c);
        switch(i){case 0:f.p.b.submit_error=-ENOMEM;break;case 1:f.p.b.submit_error=-EINTR;break;
        case 2:f.p.b.fence_invalid=1;break;case 3:f.p.b.fence_invalid=2;break;
        case 4:f.p.b.fence_status=-EIO;break;case 5:f.p.b.fence_status=0;break;
        case 6:f.p.b.wait_error=-ETIMEDOUT;break;case 7:f.p.b.wait_error=-EINTR;break;
        case 8:f.p.b.wait_error=-ENODEV;break;case 9:f.p.fence_alias=1;break;default:f.p.fence_alias=2;break;}
        CHECK(lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r)!=0);
        CHECK(c.state==LT_QUARANTINED && f.p.b.submits==1 && !f.p.b.closes && !f.p.b.unmaps && !f.p.b.bad);
        CHECK(f.allocated && f.p.owner_fd && f.p.owner_map && f.p.export_fd && f.p.import_handle && f.p.b.fd_live && f.p.b.mapped[0] && f.p.b.mapped[1]);
        CHECK(lt_cleanup(&c)==-EBUSY && !f.p.b.closes && !f.p.b.unmaps && !f.read_starts);
    }
    for(i=0;i<18;++i){foreign_setup(&f,&c);
        if(i<2)f.bad_cap=(int)i+1;
        else if(i<6)f.bad_format=(int)i-1;
        else if(i==6)f.bad_buffers=1;
        else if(i<12)f.bad_plane=(int)i-6;
        else if(i<15)f.p.export_bad=(int)i-11;
        else if(i<17)f.p.import_bad=(int)i-14;
        else f.p.b.mutated_word=1;
        CHECK(lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r)!=0);
        CHECK(!f.p.b.submits && !f.p.b.bad && !f.allocated && !f.p.owner_fd && !f.p.export_fd && !f.p.b.fd_live);
    }
    foreign_setup(&f,&c);f.bad_cap=3;
    CHECK(lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r)==-ENODEV && !f.p.b.submits && !f.p.b.bad);
    foreign_setup(&f,&c);f.bad_buffers=2;
    CHECK(lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r)==-ENOTSUP && !f.p.b.submits && !f.p.b.bad);
    foreign_setup(&f,&c);c.ops.open_vpu=NULL;
    CHECK(lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r)==-EINVAL && !f.p.b.calls);
    foreign_setup(&f,&c);c.prime_role=3;c.dmabuf_fd=10;
    CHECK(lt_foreign_sync(&c,DMA_BUF_SYNC_RW)==-EINVAL && !f.p.b.calls);
    CHECK(lt_foreign_sync(NULL,DMA_BUF_SYNC_READ)==-EINVAL);
    CHECK(lt_v4l2_source_make(NULL,NULL,0,NULL)==-EINVAL);
    foreign_setup(&f,&c);f.bad_plane=6;
    CHECK(lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r)==-ENOTSUP && !f.p.b.submits && !f.p.b.bad);
    for(i=5;i<=7;++i){foreign_setup(&f,&c);f.bad_format=(int)i;
        CHECK(lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r)==-ENOTSUP && !f.p.b.submits && !f.p.b.bad);
        CHECK(c.foreign_stage==4 && c.foreign_formats[1].width==64 && c.foreign_formats[1].error==0);
        CHECK(!lt_prime_result_json(out,sizeof(out),&c,&r) && strstr(out,"format_attempts"));
        if(i==5)CHECK(c.foreign_formats[1].sizeimage==6144 && c.foreign_sizeimage==6144);
        if(i==6)CHECK(c.foreign_formats[1].sizeimage==7201 && c.foreign_sizeimage==7201);
    }
    foreign_setup(&f,&c);f.bad_plane=7;
    CHECK(lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r)==-ENOTSUP && !f.p.b.submits && !f.p.b.bad);
    CHECK(c.foreign_stage==6 && !lt_prime_result_json(out,sizeof(out),&c,&r));
    /* QUERYBUF reports logical7200; PAGE_ALIGN8192 belongs to allocator. */
    foreign_setup(&f,&c);f.bad_plane=8;
    CHECK(lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r)==-ENOTSUP && !f.p.b.submits && !f.p.b.bad);
    CHECK(c.foreign_stage==6 && c.foreign_plane_bytes==8192 && !c.prime_exports && !c.prime_imports);
    CHECK(!lt_prime_result_json(out,sizeof(out),&c,&r));
    foreign_setup(&f,&c);f.read_stale=1;
    CHECK(lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r)==-EBADMSG && r.bo_match[0]==1 && r.bo_match[1]==0 && !f.p.b.bad);
    foreign_setup(&f,&c);f.p.wrong_backing=1;
    CHECK(lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r)==-EBADMSG && !r.pixel_match && !f.p.b.bad);
    return 0;
}
static int emit_foreign_json(void)
{
    struct foreign_fake f;struct lt_context c;struct lt_result r;char out[LT_PRIME_RESULT_JSON_BYTES];
    foreign_setup(&f,&c);
    if(lt_execute_v4l2_copy_source(&c,"/dev/dri/renderD128",500,&r) || lt_prime_result_json(out,sizeof(out),&c,&r))return 1;
    fputs(out,stdout);return 0;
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


static int diagnostic_capture_checks(void)
{
    struct fake f;struct lt_context c;struct lt_result r;struct lt_fixture oracle;unsigned mode;
    CHECK(!lt_fixture_make(LE2D_OVER,&oracle));
    for(mode=0;mode<3;++mode){setup(&f,&c);
        if(mode==1)f.pixel_corrupt=1;
        if(mode==2)f.source_corrupt=1;
        CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r)==(mode?-EBADMSG:0));
        CHECK(r.fence_checked && r.fence_status==1 && !r.readback_fini_error);
        CHECK(r.captured_bo_bytes[0]==LT_BO_BYTES && r.captured_bo_bytes[1]==LT_BO_BYTES);
        CHECK(r.bo_match[0]==(mode!=1) && r.bo_match[1]==(mode!=2));
        CHECK(r.comparison_failed==(mode!=0));
        CHECK(r.crc32[0]==lt_crc32(r.actual[0],LT_BO_BYTES) && r.crc32[1]==lt_crc32(r.actual[1],LT_BO_BYTES));
        if(mode==1)oracle.expected[0]^=1u;
        if(mode==2)oracle.source[1]^=1u;
        CHECK(!memcmp(r.actual[0],oracle.expected,LT_BO_BYTES));
        CHECK(!memcmp(r.actual[1],oracle.source,LT_BO_BYTES));
        if(mode==1)oracle.expected[0]^=1u;
        if(mode==2)oracle.source[1]^=1u;
        CHECK(f.submits==1 && !f.fd_live && !f.bad); /* captures survive normal cleanup */
    }
    for(mode=1;mode<=2;++mode){setup(&f,&c);f.fail_read_fini_at=mode;
        CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r)==-EBADMSG);
        CHECK(r.fence_checked && r.fence_status==1 && r.readback_fini_error==-EBADMSG);
        CHECK(!r.comparison_failed && r.bo_match[0]==1 && r.bo_match[1]==(mode==2?1:-1));
        CHECK(r.bytes_compared==mode*LT_BO_BYTES && r.state==LT_FAILED && !f.fd_live && !f.bad);
    }
    for(mode=0;mode<4;++mode){setup(&f,&c);
        if(mode==0)f.submit_error=-ENOMEM;
        if(mode==1)f.wait_error=-ETIMEDOUT;
        if(mode==2)f.fence_status=-EIO;
        if(mode==3)f.fence_status=0;
        CHECK(lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r)!=0 && c.state==LT_QUARANTINED);
        CHECK(!r.captured_bo_bytes[0] && !r.captured_bo_bytes[1] && r.bo_match[0]==-1 && r.bo_match[1]==-1);
        CHECK(!r.bytes_compared && !r.comparison_failed && f.prep_total==2);
        CHECK(lt_cleanup(&c)==-EBUSY && !f.closes && !f.unmaps);
    }
    return 0;
}


static int diagnostic_serializer_checks(void)
{
    struct fake f;struct lt_context c;struct lt_result r;char out[LT_RESULT_JSON_BYTES],small[18];
    setup(&f,&c);CHECK(!lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r));
    CHECK(!lt_result_json(out,sizeof(out),LE2D_OVER,&r));
    CHECK(strlen(out)<sizeof(out) && strstr(out,"\"actual_target_hex\":\"")!=NULL);
    memset(small,0x5a,sizeof(small));
    CHECK(lt_result_json(small+1,16,LE2D_OVER,&r)==-ENOSPC);
    CHECK(small[0]==0x5a && small[17]==0x5a && small[1]=='\0');
    r.captured_bo_bytes[0]=LT_BO_BYTES+1u;
    CHECK(lt_result_json(out,sizeof(out),LE2D_OVER,&r)==-EINVAL && !out[0]);
    r.captured_bo_bytes[0]=LT_BO_BYTES;r.fence_checked=0;
    CHECK(lt_result_json(out,sizeof(out),LE2D_OVER,&r)==-EINVAL);
    r.fence_checked=1;r.bo_match[0]=-1;
    CHECK(lt_result_json(out,sizeof(out),LE2D_OVER,&r)==-EINVAL);
    return 0;
}
static int emit_diagnostic_fixture(int mode)
{
    struct fake f;struct lt_context c;struct lt_result r;char out[LT_RESULT_JSON_BYTES];int e;
    setup(&f,&c);if(mode==1)f.submit_error=-ENOMEM;else if(mode==2)f.fail_read_fini_at=2;else f.pixel_corrupt=1;
    e=lt_execute(&c,"/dev/dri/renderD128",LE2D_OVER,500,&r);
    if(e!=(mode==1?-ENOMEM:-EBADMSG) || lt_result_json(out,sizeof(out),LE2D_OVER,&r))return 1;
    fputs(out,stdout);return 0;
}

static int matrix_qualification(uint32_t kind,uint32_t source_crc,uint32_t target_crc)
{
    struct fake f;struct lt_context c;struct lt_result r;struct lt_fixture fixture;
    struct lt_packet p;struct lt_binding binds[2]={{1,1,LT_BO_BYTES,11},{2,1,LT_BO_BYTES,12}};
    const uint32_t states[][2]={{0x1204,32},{0x120c,0x06000000u},{0x1210,0},
        {0x1214,0x00600008u},{0x1234,0x2006},{0x125c,0x0030ccccu},
        {0x1260,0},{0x1264,0x00600008u},{0x127c,1},{0x1280,0x31000000u},
        {0x12bc,0},{0x12d0,0}};
    size_t j;uint32_t value;unsigned count,at,i;
    CHECK(!lt_fixture_make(kind,&fixture));
    CHECK(memcmp(fixture.initial,fixture.expected,LT_BO_BYTES)!=0);
    CHECK(fixture.frame.target.height==96 && fixture.frame.target.width==8 && fixture.frame.op_count==1);
    CHECK(fixture.frame.ops[0].kind==LE2D_OVER && fixture.frame.ops[0].opacity==255);
    CHECK(fixture.frame.ops[0].source.height==96 && fixture.frame.target.planes[0].bytes==4096);
    CHECK(lt_crc32(fixture.source,LT_BO_BYTES)==source_crc);
    CHECK(lt_crc32(fixture.expected,LT_BO_BYTES)==target_crc);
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
    setup(&f,&c);CHECK(!lt_execute(&c,"/dev/dri/renderD128",kind,500,&r));
    CHECK(r.state==LT_RETIRED && r.pixel_match && !r.error && !r.cleanup_error && r.bytes_compared==8192u);
    CHECK(r.crc32[0]==target_crc && r.crc32[1]==source_crc);
    CHECK(f.submits==1 && f.prep_total==4 && f.fini_attempts==4 && !f.fd_live && !f.bad);
    count=f.calls;CHECK(count>30 && count<100);
    for(at=1;at<=count;++at){int e;unsigned calls;
        setup(&f,&c);f.fail_at=at;e=lt_execute(&c,"/dev/dri/renderD128",kind,500,&r);
        CHECK(e && f.hit && !f.bad && f.submits<=1 && f.prep_total==f.fini_attempts);
        calls=f.calls;CHECK(lt_execute(&c,"/dev/dri/renderD128",kind,500,&r)!=0);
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
        CHECK(lt_execute(&c,"/dev/dri/renderD128",kind,500,&r)!=0);
        CHECK(c.state==LT_QUARANTINED && f.submits==1 && !f.closes && !f.unmaps && !f.bad);
        CHECK(f.prep_total==2 && f.fini_attempts==2 && !r.bytes_compared && !r.pixel_match);
        CHECK(lt_cleanup(&c)==-EBUSY);
    }
    for(i=0;i<2;++i){setup(&f,&c);if(i)f.source_corrupt=1;else f.pixel_corrupt=1;
        CHECK(lt_execute(&c,"/dev/dri/renderD128",kind,500,&r)==-EBADMSG);
        CHECK(!r.pixel_match && !f.fd_live && !f.bad);}
    for(i=1;i<=13;++i){setup(&f,&c);f.mutated_word=(int)i;
        CHECK(lt_execute(&c,"/dev/dri/renderD128",kind,500,&r)==-ENODEV);
        CHECK(!f.new_count && !f.submits && !f.fd_live && !f.bad);}
    setup(&f,&c);f.customer_bad=1;
    CHECK(lt_execute(&c,"/dev/dri/renderD128",kind,500,&r)==-ENODEV && !f.new_count && !f.submits);
    return 0;
}


static int emit_matrix_fixture(uint32_t kind)
{
    struct lt_fixture f;struct lt_packet p;unsigned i,j;
    const uint8_t *data[3];const char *names[3]={"source","initial","expected"};
    struct lt_binding b[2]={{1,1,4096,11},{2,1,4096,12}};
    if(lt_fixture_make(kind,&f)||lt_build(&f.frame,b,2,&p))return 1;
    data[0]=f.source;data[1]=f.initial;data[2]=f.expected;
    printf("{\"scope\":\"HOST_FIXTURE_ONLY_NO_GPU\",\"case\":%u",kind);
    for(j=0;j<3;++j){printf(",\"%s_hex\":\"",names[j]);for(i=0;i<4096;++i)printf("%02x",(unsigned)data[j][i]);printf("\"");}
    printf(",\"words\":[");for(i=0;i<p.record.word_count;++i)printf("%s%u",i?",":"",p.record.words[i]);
    puts("]}");return 0;
}


static int rotation_qualification(void)
{
    struct lt_fixture fixture;struct lt_packet packet;struct le2d_record record;struct le2d_decline why;
    struct lt_binding bindings[2]={{1,1,4096,11},{2,1,4096,12}};
    struct fake fake;struct lt_context c;struct lt_result r;unsigned i,total,at;char json[LT_RESULT_JSON_BYTES];
    CHECK(!lt_fixture_make(LT_CASE_ROTATE_CCW_OWNED,&fixture));
    CHECK(!lt_rotation_check(&fixture.frame));
    CHECK(le2d_validate(&fixture.frame,&why)==LE2D_UNSUPPORTED); /* Global M0 remains declined. */
    CHECK(!lt_build(&fixture.frame,bindings,2,&packet));
    CHECK(packet.record.word_count==94 && packet.record.reloc_count==2 && packet.nr_bos==2 && packet.nr_relocs==2);
    CHECK(!memcmp(packet.record.words,rotation_words,sizeof(rotation_words)));
    CHECK(packet.bos[0].handle==12 && packet.bos[0].flags==1 && !packet.bos[0].presumed);
    CHECK(packet.bos[1].handle==11 && packet.bos[1].flags==3 && !packet.bos[1].presumed);
    CHECK(packet.relocs[0].submit_offset==188 && packet.relocs[1].submit_offset==196 &&
          packet.relocs[0].reloc_offset==64 && packet.relocs[1].reloc_offset==64 &&
          !packet.relocs[0].flags && !packet.relocs[1].flags);
    CHECK(lt_rotation_fixture(NULL)==-EINVAL && lt_rotation_check(NULL)==-EINVAL);
    CHECK(lt_rotation_encode(NULL,&record)==-EINVAL && !record.word_count);
    CHECK(lt_rotation_encode(&fixture.frame,NULL)==-EINVAL);
    for(i=0;i<36;++i){struct le2d_frame badframe=fixture.frame;
        struct le2d_op *o=&badframe.ops[0];
        switch(i){case 0:badframe.abi=0;break;case 1:badframe.frame_id=2;break;
        case 2:badframe.scene_generation=2;break;case 3:badframe.op_count=2;break;
        case 4:badframe.target.format=LE2D_XR24;break;case 5:badframe.target.width=8;break;
        case 6:badframe.target.height=16;break;case 7:badframe.target.modifier=1;break;
        case 8:badframe.target.plane_count=2;break;case 9:badframe.target.planes[0].storage_id=2;break;
        case 10:badframe.target.planes[0].generation=2;break;case 11:badframe.target.planes[0].bytes=8192;break;
        case 12:badframe.target.planes[0].offset=128;break;case 13:badframe.target.planes[0].stride=32;break;
        case 14:o->source.format=LE2D_NV12;break;case 15:o->source.width=16;break;
        case 16:o->source.height=8;break;case 17:o->source.modifier=1;break;
        case 18:o->source.plane_count=2;break;case 19:o->source.planes[0].storage_id=1;break;
        case 20:o->source.planes[0].generation=2;break;case 21:o->source.planes[0].bytes=8192;break;
        case 22:o->source.planes[0].offset=128;break;case 23:o->source.planes[0].stride=64;break;
        case 24:o->kind=LE2D_COPY;break;case 25:o->rotation=90;break;
        case 26:o->opacity=254;break;case 27:o->color=LE2D_BT601_LIMITED;break;
        case 28:o->argb=1;break;case 29:o->src.x=1;break;case 30:o->src.w=7;break;
        case 31:o->dst.x=1;break;case 32:o->dst.w=15;break;case 33:o->clip.h=7;break;
        case 34:o->clip.x=1;break;default:badframe.op_count=0;break;}
        memset(&record,0xa5,sizeof(record));CHECK(lt_rotation_encode(&badframe,&record)==-EINVAL);
        CHECK(!record.word_count && !record.reloc_count && !record.words[0]);
        CHECK(lt_build(&badframe,bindings,2,&packet)==-EINVAL && !packet.nr_bos && !packet.record.word_count);
    }
    CHECK(!lt_build(&fixture.frame,bindings,2,&packet));
    { struct mock_storage stores[2]={{1,1,fixture.initial,LT_BO_BYTES},{2,1,fixture.source,LT_BO_BYTES}};
      for(i=0;i<94;++i){struct le2d_record changed=packet.record;changed.words[i]^=1;
        CHECK(rotation_mock_execute(&changed,stores,2)==-EINVAL);}
      for(i=0;i<2;++i){struct le2d_record changed=packet.record;changed.relocs[i].offset=128;
        CHECK(rotation_mock_execute(&changed,stores,2)==-EINVAL);}
    }
    setup(&fake,&c);CHECK(!lt_execute(&c,"/dev/dri/renderD128",LT_CASE_ROTATE_CCW_OWNED,500,&r));
    CHECK(r.state==LT_RETIRED && r.pixel_match && !r.error && !r.cleanup_error && r.fence_checked && r.fence_status==1);
    CHECK(r.bytes_compared==8192 && r.captured_bo_bytes[0]==4096 && r.captured_bo_bytes[1]==4096);
    CHECK(!memcmp(r.actual[0],fixture.expected,4096) && !memcmp(r.actual[1],fixture.source,4096));
    CHECK(fake.submits==1 && fake.prep_total==4 && fake.fini_attempts==4 && !fake.bad);
    CHECK(!lt_result_json(json,sizeof(json),LT_CASE_ROTATE_CCW_OWNED,&r));
    total=fake.calls;
    for(at=1;at<=total;++at){unsigned calls;int e;
        setup(&fake,&c);fake.fail_at=at;e=lt_execute(&c,"/dev/dri/renderD128",LT_CASE_ROTATE_CCW_OWNED,500,&r);
        CHECK(e && fake.hit && !fake.bad && fake.submits<=1 && fake.prep_total==fake.fini_attempts);
        calls=fake.calls;CHECK(lt_execute(&c,"/dev/dri/renderD128",LT_CASE_ROTATE_CCW_OWNED,500,&r)!=0 && fake.calls==calls);
        if(c.state==LT_QUARANTINED){CHECK(lt_cleanup(&c)==-EBUSY && !fake.closes && !fake.unmaps);
            CHECK(fake.live[0] && fake.live[1] && fake.mapped[0] && fake.mapped[1] && fake.fd_live);}
        else CHECK(!fake.fd_live && !fake.live[0] && !fake.live[1]);
    }
    for(i=0;i<9;++i){setup(&fake,&c);
        switch(i){case 0:fake.submit_error=-ENOMEM;break;case 1:fake.submit_error=-EINTR;break;
        case 2:fake.fence_invalid=1;break;case 3:fake.fence_invalid=2;break;case 4:fake.fence_status=-EIO;break;
        case 5:fake.fence_status=0;break;case 6:fake.wait_error=-ETIMEDOUT;break;
        case 7:fake.wait_error=-EINTR;break;default:fake.wait_error=-ENODEV;break;}
        CHECK(lt_execute(&c,"/dev/dri/renderD128",LT_CASE_ROTATE_CCW_OWNED,500,&r)!=0 && c.state==LT_QUARANTINED);
        CHECK(fake.submits==1 && !fake.closes && !fake.unmaps && !fake.bad);
        CHECK(lt_cleanup(&c)==-EBUSY && fake.live[0] && fake.live[1]);
    }
    for(i=1;i<=13;++i){setup(&fake,&c);fake.mutated_word=(int)i;
        CHECK(lt_execute(&c,"/dev/dri/renderD128",LT_CASE_ROTATE_CCW_OWNED,500,&r)==-ENODEV && !fake.new_count && !fake.submits);}
    setup(&fake,&c);fake.customer_bad=1;
    CHECK(lt_execute(&c,"/dev/dri/renderD128",LT_CASE_ROTATE_CCW_OWNED,500,&r)==-ENODEV && !fake.new_count);
    setup(&fake,&c);fake.pixel_corrupt=1;
    CHECK(lt_execute(&c,"/dev/dri/renderD128",LT_CASE_ROTATE_CCW_OWNED,500,&r)==-EBADMSG && !r.pixel_match && r.bo_match[0]==0 && r.bo_match[1]==1 && !fake.bad);
    setup(&fake,&c);fake.source_corrupt=1;
    CHECK(lt_execute(&c,"/dev/dri/renderD128",LT_CASE_ROTATE_CCW_OWNED,500,&r)==-EBADMSG && !r.pixel_match && r.bo_match[0]==1 && r.bo_match[1]==0 && !fake.bad);
    setup(&fake,&c);c.prime_role=1;
    CHECK(lt_execute(&c,"/dev/dri/renderD128",LT_CASE_ROTATE_CCW_OWNED,500,&r)==-EINVAL && !fake.calls);
    return 0;
}
static int emit_rotation_json(void)
{
    struct fake fake;struct lt_context c;struct lt_result r;char out[LT_RESULT_JSON_BYTES];
    setup(&fake,&c);if(lt_execute(&c,"/dev/dri/renderD128",LT_CASE_ROTATE_CCW_OWNED,500,&r))return 1;
    if(lt_result_json(out,sizeof(out),LT_CASE_ROTATE_CCW_OWNED,&r))return 1;
    fputs(out,stdout);return 0;
}

int main(int argc,char **argv)
{
    if(argc==2 && !strcmp(argv[1],"--rotation-json"))return emit_rotation_json();
    if(argc==2 && !strcmp(argv[1],"--rotation-fixture-json"))return emit_matrix_fixture(LT_CASE_ROTATE_CCW_OWNED);
    if(argc==2 && !strcmp(argv[1],"--foreign-json"))return emit_foreign_json();
    if(argc==2 && !strcmp(argv[1],"--prime-destination-json"))return emit_prime_destination_json();
    if(argc==2 && !strcmp(argv[1],"--prime-json"))return emit_prime_json();
    if(argc==2 && !strcmp(argv[1],"--matrix-fixture-json"))return emit_matrix_fixture(LT_CASE_OVER_MATRIX);
    if(argc==2 && !strcmp(argv[1],"--alpha-matrix-fixture-json"))return emit_matrix_fixture(LT_CASE_OVER_ALPHA_MATRIX);
    unsigned i;struct lt_fixture f;
    if(argc==2 && !strcmp(argv[1],"--diagnostic-json-mismatch"))return emit_diagnostic_fixture(0);
    if(argc==2 && !strcmp(argv[1],"--diagnostic-json-quarantine"))return emit_diagnostic_fixture(1);
    if(argc==2 && !strcmp(argv[1],"--diagnostic-json-fini-error"))return emit_diagnostic_fixture(2);
    if(argc!=1)return 2;
    CHECK(lt_crc32((const uint8_t *)"123456789",9)==0xcbf43926u);
    if(rotation_qualification()||foreign_qualification()||prime_destination_qualification()||prime_qualification()||success_and_faults()||negative_modes()||build_checks()||copy_qualification()||alpha_qualification()||diagnostic_capture_checks()||diagnostic_serializer_checks()||matrix_qualification(LT_CASE_OVER_MATRIX,582545151u,3722499171u)||matrix_qualification(LT_CASE_OVER_ALPHA_MATRIX,289321260u,3715821098u))return 1;
    printf("{\"pass\":true,\"checks\":%u,\"device_execution\":false,\"backend\":\"fake-uapi\",\"gpu_qualified\":false,\"fixtures\":[",checks);
    for(i=LE2D_CLEAR;i<=LE2D_OVER;++i){
        if(lt_fixture_make(i,&f))return 1;
        printf("%s{\"case\":%u,\"source_crc32\":%u,\"initial_crc32\":%u,\"expected_crc32\":%u}",
            i==LE2D_CLEAR?"":",",i,lt_crc32(f.source,LT_BO_BYTES),lt_crc32(f.initial,LT_BO_BYTES),lt_crc32(f.expected,LT_BO_BYTES));
    }
    puts("]}");
    return 0;
}
