/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include "le2d_transport.h"
#include "linux/sync_file.h"
#include <errno.h>
#include <string.h>
#include <limits.h>
#include <fcntl.h>
#include "linux/dma-buf.h"

uint32_t lt_crc32(const uint8_t *p,size_t n)
{
    uint32_t c=0xffffffffu;size_t i;unsigned bit;
    for(i=0;i<n;++i){c^=p[i];for(bit=0;bit<8;++bit)c=(c>>1)^((c&1u)?0xedb88320u:0u);}
    return ~c;
}
static struct le2d_image image(uint64_t id)
{
    struct le2d_image i={0};i.format=LE2D_AR24;i.width=8;i.height=6;i.plane_count=1;
    i.planes[0]=(struct le2d_plane){id,1,LT_BO_BYTES,64,32};return i;
}
static void put(uint8_t *p,uint32_t x,uint32_t y,uint32_t c)
{
    size_t o=64u+(size_t)y*32u+(size_t)x*4u;
    p[o]=(uint8_t)c;p[o+1]=(uint8_t)(c>>8);p[o+2]=(uint8_t)(c>>16);p[o+3]=(uint8_t)(c>>24);
}
int lt_fixture_make(uint32_t kind,struct lt_fixture *f)
{
    uint32_t x,y,height;struct le2d_op *o;struct le2d_ram dst,src;
    int alpha_matrix=kind==LT_CASE_OVER_ALPHA_MATRIX;
    int matrix=kind==LT_CASE_OVER_MATRIX || alpha_matrix;
    if(kind==LT_CASE_ROTATE_CCW_OWNED)return lt_rotation_fixture(f);
    if(!f || (kind!=LE2D_CLEAR && kind!=LE2D_COPY && kind!=LE2D_OVER && !matrix))return -EINVAL;
    height=matrix?96u:6u;
    memset(f,0,sizeof(*f));memset(f->initial,0xa5,sizeof(f->initial));memset(f->source,0x5a,sizeof(f->source));
    for(y=0;y<height;++y)for(x=0;x<8;++x){
        static const uint32_t alphas[]={0,1,127,128,254,255};
        uint32_t a=alphas[(x+y)%6u],d=alphas[(2u*x+y+2u)%6u];
        if(matrix){
            uint32_t n=y*8u+x,group=n/256u;
            a=alpha_matrix?(group==0u?2u:group==1u?64u:128u):n%256u;
            d=alpha_matrix?n%256u:(group==0u?86u:group==1u?254u:255u);
        }
        put(f->source,x,y,(a<<24)|((matrix?a*5u/7u:a*x/7u)<<16)|((a/3u)<<8)|(a/2u));
        put(f->initial,x,y,(d<<24)|((d/4u)<<16)|((d/2u)<<8)|d);
    }
    f->frame.abi=LE2D_ABI;f->frame.frame_id=1;f->frame.scene_generation=1;
    f->frame.target=image(1);f->frame.target.height=height;
    f->frame.op_count=1;o=&f->frame.ops[0];
    o->kind=matrix?LE2D_OVER:kind;o->source=image(2);o->source.height=height;
    o->opacity=255;o->color=LE2D_RGB;
    o->src=matrix?(struct le2d_rect){0,0,8,96}:(struct le2d_rect){1,1,4,4};
    o->dst=matrix?(struct le2d_rect){0,0,8,96}:(struct le2d_rect){2,1,4,4};
    o->clip=matrix?(struct le2d_rect){0,0,8,96}:(struct le2d_rect){3,1,3,4};o->argb=0xff335577u;
    memcpy(f->expected,f->initial,sizeof(f->expected));
    dst=(struct le2d_ram){{f->expected,NULL},{LT_BO_BYTES,0}};
    src=(struct le2d_ram){{f->source,NULL},{LT_BO_BYTES,0}};
    return le2d_reference(&f->frame.target,dst,o,src)==LE2D_OK ? 0:-EINVAL;
}
static int bind_find(const struct lt_binding *b,size_t n,uint64_t id,uint64_t gen)
{
    size_t i;for(i=0;i<n;++i)if(b[i].id==id && b[i].generation==gen)return (int)i;
    return -1;
}
static int bound_image(const struct le2d_image *im,const struct lt_binding *b,size_t n)
{
    uint32_t p;for(p=0;p<im->plane_count;++p){
        const struct le2d_plane *v=&im->planes[p];int i=bind_find(b,n,v->storage_id,v->generation);
        if(i<0 || v->bytes!=b[(size_t)i].bytes)return -EINVAL;
    }
    return 0;
}
int lt_build(const struct le2d_frame *f,const struct lt_binding *b,size_t n,struct lt_packet *out)
{
    size_t i,j;struct le2d_decline why;int rotating;
    if(!out)return -EINVAL;
    memset(out,0,sizeof(*out));
    if(!f || !b || !n || n>LT_MAX_BOS)return -EINVAL;
    /* Re-encode validated frames. This API never accepts arbitrary raw packets. */
    rotating=f->op_count==1 && f->ops[0].kind==LE2D_ROTATE;
    if(rotating){if(lt_rotation_check(f))return -EINVAL;}
    else if(le2d_validate(f,&why)!=LE2D_OK)return -EINVAL;
    for(i=0;i<n;++i){
        if(!b[i].id || !b[i].generation || !b[i].handle || !b[i].bytes || b[i].bytes>LT_MAX_BYTES)return -EINVAL;
        for(j=0;j<i;++j)if(b[i].handle==b[j].handle || b[i].id==b[j].id)return -EINVAL;
    }
    if(bound_image(&f->target,b,n))return -EINVAL;
    for(i=0;i<f->op_count;++i)
        if(f->ops[i].kind!=LE2D_CLEAR && bound_image(&f->ops[i].source,b,n))return -EINVAL;
    if(rotating){if(lt_rotation_encode(f,&out->record))return -EINVAL;}
    else if(le2d_encode(f,&out->record,&why)!=LE2D_OK)return -EINVAL;
    for(i=0;i<out->record.reloc_count;++i){
        const struct le2d_reloc *r=&out->record.relocs[i];int idx=bind_find(b,n,r->storage_id,r->generation);
        uint32_t bi;
        if(idx<0 || r->word_index>=out->record.word_count || r->offset>=b[(size_t)idx].bytes ||
            out->record.words[r->word_index] || !r->access || r->access>3u)goto invalid;
        for(bi=0;bi<out->nr_bos;++bi)if(out->bos[bi].handle==b[(size_t)idx].handle)break;
        if(bi==out->nr_bos){if(out->nr_bos==LT_MAX_BOS)goto invalid;
            out->bos[bi].handle=b[(size_t)idx].handle;++out->nr_bos;}
        out->bos[bi].flags|=r->access;
        out->relocs[i]=(struct drm_etnaviv_gem_submit_reloc){r->word_index*4u,bi,r->offset,0};
        ++out->nr_relocs;
    }
    for(i=1;i<out->nr_relocs;++i){
        struct drm_etnaviv_gem_submit_reloc v=out->relocs[i];j=i;
        while(j && out->relocs[j-1].submit_offset>v.submit_offset){out->relocs[j]=out->relocs[j-1];--j;}
        out->relocs[j]=v;
    }
    for(i=1;i<out->nr_relocs;++i)if(out->relocs[i-1].submit_offset==out->relocs[i].submit_offset)goto invalid;
    return 0;
invalid:
    memset(out,0,sizeof(*out));return -EINVAL;
}
void lt_init(struct lt_context *c,const struct lt_ops *ops)
{
    if(!c)return;
    memset(c,0,sizeof(*c));if(ops)c->ops=*ops;c->fd=-1;c->fence_fd=-1;
    c->producer_fd=-1;c->dmabuf_fd=-1;c->producer_match=-1;
}
static int request(struct lt_context *c,unsigned long op,void *arg)
{return c->ops.request(c->ops.user,c->fd,op,arg);}
static int param(struct lt_context *c,uint32_t core,uint32_t p,uint64_t *v)
{
    struct drm_etnaviv_param a={core,p,0};int e=request(c,DRM_IOCTL_ETNAVIV_GET_PARAM,&a);
    if(!e)*v=a.value;
    return e;
}
static int identify(struct lt_context *c,struct lt_result *r)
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
static int prime_buffer_make(struct lt_context *c,const char *path,const uint8_t *source,
                             uint64_t deadline,uint32_t *imported)
{
    struct lt_context owner;struct lt_result identity;
    struct drm_etnaviv_gem_new n={LT_BO_BYTES,ETNA_BO_CACHED|ETNA_BO_FORCE_MMU,0};
    struct drm_etnaviv_gem_info m={0};struct drm_prime_handle share={0,DRM_CLOEXEC|DRM_RDWR,-1};
    struct drm_prime_handle in={0,0,-1};struct drm_etnaviv_gem_cpu_prep cpu={0};
    struct drm_etnaviv_gem_cpu_fini done={0};int fd,e;
    *imported=0;
    if(c->prime_role==3)return lt_v4l2_source_make(c,source,deadline,imported);
    fd=c->ops.open_render(c->ops.user,path);if(fd<0)return fd;
    if(fd==c->fd)return -EPROTO;
    c->producer_fd=fd;
    lt_init(&owner,&c->ops);owner.fd=fd;memset(&identity,0,sizeof(identity));
    e=identify(&owner,&identity);if(e)return e;
    e=c->ops.request(c->ops.user,fd,DRM_IOCTL_ETNAVIV_GEM_NEW,&n);if(e)return e;
    if(!n.handle)return -EPROTO;
    c->producer_bo.handle=n.handle;m.handle=n.handle;
    e=c->ops.request(c->ops.user,fd,DRM_IOCTL_ETNAVIV_GEM_INFO,&m);if(e)return e;
    if(m.offset%4096u || m.offset>INT64_MAX)return -EINVAL;
    e=c->ops.map(c->ops.user,fd,m.offset,LT_BO_BYTES,&c->producer_bo.map);if(e)return e;
    if(!c->producer_bo.map)return -EINVAL;
    cpu.handle=n.handle;cpu.op=ETNA_PREP_WRITE;
    cpu.timeout.tv_sec=(int64_t)(deadline/1000000000u);cpu.timeout.tv_nsec=(int64_t)(deadline%1000000000u);
    e=c->ops.request(c->ops.user,fd,DRM_IOCTL_ETNAVIV_GEM_CPU_PREP,&cpu);if(e)return e;
    memcpy(c->producer_bo.map,source,LT_BO_BYTES);done.handle=n.handle;
    e=c->ops.request(c->ops.user,fd,DRM_IOCTL_ETNAVIV_GEM_CPU_FINI,&done);if(e)return e;
    c->producer_initialized=1;share.handle=n.handle;
    e=c->ops.request(c->ops.user,fd,DRM_IOCTL_PRIME_HANDLE_TO_FD,&share);if(e)return e;
    if(share.fd<0 || share.fd==c->fd || share.fd==fd)return -EPROTO;
    c->dmabuf_fd=share.fd;c->prime_exports=1;in.fd=share.fd;
    e=request(c,DRM_IOCTL_PRIME_FD_TO_HANDLE,&in);if(e)return e;
    if(!in.handle || in.handle==c->bo[0].handle)return -EPROTO;
    *imported=in.handle;c->prime_imports=1;return 0;
}
static int prime_destination_readback(struct lt_context *c,const uint8_t *expected,uint64_t deadline)
{
    struct drm_etnaviv_gem_cpu_prep cpu={0};struct drm_etnaviv_gem_cpu_fini done={0};int e;
    if(c->prime_role!=2 || c->state!=LT_COMPLETED || !c->producer_bo.map || !c->producer_bo.handle || c->producer_fd<0)return -EPROTO;
    cpu.handle=c->producer_bo.handle;cpu.op=ETNA_PREP_READ;
    cpu.timeout.tv_sec=(int64_t)(deadline/1000000000u);cpu.timeout.tv_nsec=(int64_t)(deadline%1000000000u);
    e=c->ops.request(c->ops.user,c->producer_fd,DRM_IOCTL_ETNAVIV_GEM_CPU_PREP,&cpu);if(e)return e;
    memcpy(c->producer_actual,c->producer_bo.map,LT_BO_BYTES);c->producer_readback_bytes=LT_BO_BYTES;
    c->producer_crc32=lt_crc32(c->producer_actual,LT_BO_BYTES);
    c->producer_match=memcmp(c->producer_actual,expected,LT_BO_BYTES)==0;done.handle=c->producer_bo.handle;
    e=c->ops.request(c->ops.user,c->producer_fd,DRM_IOCTL_ETNAVIV_GEM_CPU_FINI,&done);
    if(e)c->producer_fini_error=e;
    return e;
}
int lt_cleanup(struct lt_context *c)
{
    int error=0,e;unsigned i;
    if(!c)return -EINVAL;
    if(c->state==LT_QUARANTINED)return -EBUSY;
    if(c->cleanup_called)return -EALREADY;
    c->cleanup_called=1;
    if(c->fence_fd>=0){int fd=c->fence_fd;c->fence_fd=-1;
        e=c->ops.close_fd(c->ops.user,fd);if(e && !error)error=e;}
    for(i=2;i>0;--i){struct lt_bo *b=&c->bo[i-1];
        if(b->map){e=c->ops.unmap(c->ops.user,b->map,LT_BO_BYTES);if(e && !error)error=e;
            if(!e)b->map=NULL;}
        if(b->handle && c->fd>=0){struct drm_gem_close a={b->handle,0};b->handle=0;
            e=request(c,DRM_IOCTL_GEM_CLOSE,&a);if(e && !error)error=e;}
    }
    if(c->fd>=0){int fd=c->fd;c->fd=-1;e=c->ops.close_fd(c->ops.user,fd);if(e && !error)error=e;}
    if(c->producer_bo.map){e=c->ops.unmap(c->ops.user,c->producer_bo.map,LT_BO_BYTES);
        if(e && !error)error=e;
        if(!e)c->producer_bo.map=NULL;}
    if(c->producer_bo.handle && c->producer_fd>=0){
        struct drm_gem_close a={c->producer_bo.handle,0};c->producer_bo.handle=0;
        e=c->ops.request(c->ops.user,c->producer_fd,DRM_IOCTL_GEM_CLOSE,&a);if(e && !error)error=e;}
    if(c->producer_fd>=0){int fd=c->producer_fd;c->producer_fd=-1;
        e=c->ops.close_fd(c->ops.user,fd);if(e && !error)error=e;}
    if(c->dmabuf_fd>=0){int fd=c->dmabuf_fd;c->dmabuf_fd=-1;
        e=c->ops.close_fd(c->ops.user,fd);if(e && !error)error=e;}
    return error;
}
static int prep(struct lt_context *c,uint32_t handle,uint32_t op,uint64_t deadline)
{
    struct drm_etnaviv_gem_cpu_prep a={0};int e;unsigned retries=0;
    a.handle=handle;a.op=op;a.timeout.tv_sec=(int64_t)(deadline/1000000000u);
    a.timeout.tv_nsec=(int64_t)(deadline%1000000000u);
    do{e=request(c,DRM_IOCTL_ETNAVIV_GEM_CPU_PREP,&a);}while(e==-EINTR && ++retries<4u);
    return e;
}
static int fini(struct lt_context *c,uint32_t h)
{struct drm_etnaviv_gem_cpu_fini a={h,0};return request(c,DRM_IOCTL_ETNAVIV_GEM_CPU_FINI,&a);}
int lt_execute(struct lt_context *c,const char *path,uint32_t kind,uint32_t timeout_ms,struct lt_result *r)
{
    struct lt_fixture f;struct lt_packet packet;struct lt_binding b[2];
    struct drm_etnaviv_gem_submit a={0};struct sync_file_info info={0};
    uint64_t now,deadline;int e=0;unsigned i;int completed=0,match=1;
    if(!c || !r)return -EINVAL;
    memset(r,0,sizeof(*r));r->bo_match[0]=-1;r->bo_match[1]=-1;
    if(c->state!=LT_NEW || c->cleanup_called){r->error=-EALREADY;r->state=c->state;return -EALREADY;}
    if(!path || !c->ops.open_render || !c->ops.close_fd || !c->ops.request ||
       !c->ops.map || !c->ops.unmap || !c->ops.now_ns || !c->ops.wait_fd ||
       !timeout_ms || timeout_ms>1000u || ((c->prime_role && kind!=LE2D_COPY) || c->prime_role<0 || c->prime_role>3) || (c->prime_role==3 && !c->ops.open_vpu) || lt_fixture_make(kind,&f)){r->error=-EINVAL;return -EINVAL;}
    e=c->ops.now_ns(c->ops.user,&now);if(e)goto end;
    if(now>UINT64_MAX-5000000000ull){e=-EOVERFLOW;goto end;}
    deadline=now+5000000000ull; /* setup/readback CPU_PREP absolute upper budget */
    c->fd=c->ops.open_render(c->ops.user,path);if(c->fd<0){e=c->fd;c->fd=-1;goto end;}
    c->state=LT_OPEN;
    e=identify(c,r);if(e)goto end;
    for(i=0;i<2;++i){
        struct drm_etnaviv_gem_new n={LT_BO_BYTES,ETNA_BO_CACHED|ETNA_BO_FORCE_MMU,0};
        struct drm_etnaviv_gem_info m={0};
        if((i==1u && (c->prime_role==1 || c->prime_role==3)) || (i==0u && c->prime_role==2))
            e=prime_buffer_make(c,path,i?f.source:f.initial,deadline,&n.handle);
        else e=request(c,DRM_IOCTL_ETNAVIV_GEM_NEW,&n);
        if(e)goto end;
        if(!n.handle || (i && n.handle==c->bo[0].handle)){e=-EINVAL;goto end;}
        c->bo[i].handle=n.handle;m.handle=n.handle;
        e=request(c,DRM_IOCTL_ETNAVIV_GEM_INFO,&m);if(e)goto end;
        if(m.offset%4096u || m.offset>INT64_MAX){e=-EINVAL;goto end;}
        e=c->ops.map(c->ops.user,c->fd,m.offset,LT_BO_BYTES,&c->bo[i].map);if(e)goto end;
        if(!c->bo[i].map){e=-EINVAL;goto end;}
        if(!((i==1u && (c->prime_role==1 || c->prime_role==3)) || (i==0u && c->prime_role==2))){
            e=prep(c,n.handle,ETNA_PREP_WRITE,deadline);if(e)goto end;
            memcpy(c->bo[i].map,i?f.source:f.initial,LT_BO_BYTES);
            e=fini(c,n.handle);if(e)goto end;
        }
        b[i]=(struct lt_binding){i+1u,1,LT_BO_BYTES,n.handle};
    }
    c->state=LT_ALLOCATED;e=lt_build(&f.frame,b,2,&packet);if(e)goto end;
    c->state=LT_PREPARED;
    a.pipe=r->core;a.exec_state=ETNA_PIPE_2D;a.nr_bos=packet.nr_bos;a.nr_relocs=packet.nr_relocs;
    a.stream_size=packet.record.word_count*4u;
    a.bos=(uint64_t)(uintptr_t)packet.bos;a.relocs=(uint64_t)(uintptr_t)packet.relocs;
    a.stream=(uint64_t)(uintptr_t)packet.record.words;a.flags=ETNA_SUBMIT_FENCE_FD_OUT;a.fence_fd=-1;
    c->state=LT_ATTEMPTED;
    e=request(c,DRM_IOCTL_ETNAVIV_GEM_SUBMIT,&a); /* NEVER retry on EINTR */
    if(e)goto uncertain;
    if(a.fence_fd<0 || a.fence_fd==c->fd ||
       a.fence_fd==c->producer_fd || a.fence_fd==c->dmabuf_fd){e=-EPROTO;goto uncertain;}
    c->fence_fd=a.fence_fd;c->state=LT_INFLIGHT;
    e=c->ops.now_ns(c->ops.user,&now);if(e)goto uncertain;
    if(now>UINT64_MAX-(uint64_t)timeout_ms*1000000u){e=-EOVERFLOW;goto uncertain;}
    e=c->ops.wait_fd(c->ops.user,c->fence_fd,now+(uint64_t)timeout_ms*1000000u);if(e)goto uncertain;
    e=c->ops.request(c->ops.user,c->fence_fd,SYNC_IOC_FILE_INFO,&info);if(e)goto uncertain;
    r->fence_checked=1;r->fence_status=info.status;
    if(info.status!=1){e=-EIO;goto uncertain;}
    completed=1;c->state=LT_COMPLETED;
    e=c->ops.now_ns(c->ops.user,&now);if(e)goto end;
    if(now>UINT64_MAX-1000000000u){e=-EOVERFLOW;goto end;}deadline=now+1000000000u;
    for(i=0;i<2;++i){int finish;
        e=prep(c,c->bo[i].handle,ETNA_PREP_READ,deadline);if(e)goto end;
        if(i==1u && c->prime_role==3){
            e=lt_foreign_sync(c,DMA_BUF_SYNC_START|DMA_BUF_SYNC_READ);
            if(e){finish=fini(c,c->bo[i].handle);if(finish)r->readback_fini_error=finish;goto end;}
        }
        /* Freeze a bounded snapshot inside the existing CPU_PREP READ window.
         * Compare, CRC and serialized bytes all refer to this same snapshot. */
        memcpy(r->actual[i],c->bo[i].map,LT_BO_BYTES);r->captured_bo_bytes[i]=LT_BO_BYTES;
        r->bo_match[i]=memcmp(r->actual[i],i?f.source:f.expected,LT_BO_BYTES)==0;
        if(!r->bo_match[i])match=0;
        r->crc32[i]=lt_crc32(r->actual[i],LT_BO_BYTES);r->bytes_compared+=LT_BO_BYTES;
        {
            int sync_error=0;
            if(i==1u && c->prime_role==3)sync_error=lt_foreign_sync(c,DMA_BUF_SYNC_END|DMA_BUF_SYNC_READ);
            finish=fini(c,c->bo[i].handle);
            if(finish){r->readback_fini_error=finish;e=finish;goto end;}
            if(sync_error){e=sync_error;goto end;}
        }
    }
    if(c->prime_role==2){
        e=prime_destination_readback(c,f.expected,deadline);if(e)goto end;
        if(!c->producer_match)match=0;
    }
    r->pixel_match=match;
    if(!match){r->comparison_failed=1;e=-EBADMSG;}
    goto end;
uncertain:
    c->state=LT_QUARANTINED;r->error=e;r->state=c->state;return e;
end:
    r->error=e;r->cleanup_error=lt_cleanup(c);
    if(!e && r->cleanup_error)e=r->cleanup_error;
    r->error=e;
    c->state=(!e && completed)?LT_RETIRED:LT_FAILED;r->state=c->state;
    return e;
}
static int execute_prime_role(struct lt_context *c,const char *path,uint32_t ms,struct lt_result *r,int role)
{
    int e;
    if(!c || !r)return -EINVAL;
    if(c->state!=LT_NEW || c->cleanup_called || c->prime_role){
        memset(r,0,sizeof(*r));r->bo_match[0]=-1;r->bo_match[1]=-1;
        r->error=-EALREADY;r->state=c->state;return -EALREADY;}
    c->prime_role=role;
    e=lt_execute(c,path,LE2D_COPY,ms,r);
    if(e && c->state==LT_NEW){c->state=LT_FAILED;r->state=c->state;}
    return e;
}
int lt_execute_prime_copy_source(struct lt_context *c,const char *path,uint32_t ms,struct lt_result *r)
{return execute_prime_role(c,path,ms,r,1);}
int lt_execute_prime_copy_destination(struct lt_context *c,const char *path,uint32_t ms,struct lt_result *r)
{return execute_prime_role(c,path,ms,r,2);}

int lt_execute_v4l2_copy_source(struct lt_context *c,const char *path,uint32_t ms,struct lt_result *r)
{return execute_prime_role(c,path,ms,r,3);}
