/* SPDX-License-Identifier: MIT */
#include "panel.h"
#include <errno.h>
#include <string.h>
void lp_frame(struct le2d_frame *f)
{
    struct le2d_op *o;
    if(!f)return;
    memset(f,0,sizeof(*f));f->abi=LE2D_ABI;f->frame_id=1;f->scene_generation=1;f->op_count=1;
    f->target=(struct le2d_image){.format=LE2D_AR24,.width=LP_HEIGHT,.height=LP_WIDTH,.plane_count=1,
        .planes={{.storage_id=1,.generation=1,.bytes=LP_BO_BYTES,.offset=64,.stride=LP_HEIGHT*4u}}};
    o=&f->ops[0];o->kind=LE2D_CSC;o->rotation=270;o->opacity=255;o->color=LE2D_BT601_LIMITED;
    o->source=(struct le2d_image){.format=LE2D_NV12,.width=LP_WIDTH,.height=LP_HEIGHT,.plane_count=2,
        .planes={{.storage_id=2,.generation=1,.bytes=LP_BO_BYTES,.offset=LP_Y_OFF,.stride=LP_SOURCE_PITCH},
                 {.storage_id=2,.generation=1,.bytes=LP_BO_BYTES,.offset=LP_UV_OFF,.stride=LP_SOURCE_PITCH}}};
    o->src=(struct le2d_rect){0,0,LP_WIDTH,LP_HEIGHT};
    o->dst=o->clip=(struct le2d_rect){0,0,LP_HEIGHT,LP_WIDTH};
}
static int rect(struct le2d_rect a,uint32_t w,uint32_t h)
{return !a.x && !a.y && a.w==w && a.h==h;}
static int image(const struct le2d_image *i,uint64_t id,uint32_t w,uint32_t h,uint32_t pitch)
{
    const struct le2d_plane *p=&i->planes[0];
    return i->format==LE2D_AR24 && i->width==w && i->height==h && !i->modifier && i->plane_count==1 &&
        p->storage_id==id && p->generation==1 && p->bytes==LP_BO_BYTES && p->offset==64 && p->stride==pitch;
}
static int source(const struct le2d_image *i)
{
    const struct le2d_plane *a=&i->planes[0],*b=&i->planes[1];
    return i->format==LE2D_NV12 && i->width==LP_WIDTH && i->height==LP_HEIGHT && !i->modifier && i->plane_count==2 &&
        a->storage_id==2 && b->storage_id==2 && a->generation==1 && b->generation==1 && a->bytes==LP_BO_BYTES && b->bytes==LP_BO_BYTES &&
        a->offset==LP_Y_OFF && b->offset==LP_UV_OFF && a->stride==LP_SOURCE_PITCH && b->stride==LP_SOURCE_PITCH;
}
static int check(const struct le2d_frame *f)
{
    const struct le2d_op *o;
    if(!f || f->abi!=LE2D_ABI || f->frame_id!=1 || f->scene_generation!=1 || f->op_count!=1)return -EINVAL;
    o=&f->ops[0];
    return image(&f->target,1,LP_HEIGHT,LP_WIDTH,LP_HEIGHT*4u) &&
        source(&o->source) && o->kind==LE2D_CSC && o->rotation==270 &&
        o->opacity==255 && o->color==LE2D_BT601_LIMITED && !o->argb && rect(o->src,LP_WIDTH,LP_HEIGHT) &&
        rect(o->dst,LP_HEIGHT,LP_WIDTH) && rect(o->clip,LP_HEIGHT,LP_WIDTH)?0:-EINVAL;
}
static void state(struct le2d_record *r,uint32_t reg,uint32_t value)
{r->words[r->word_count++]=0x08010000u|(reg>>2);r->words[r->word_count++]=value;}
static void address(struct le2d_record *r,uint32_t reg,uint64_t id,uint64_t offset,uint32_t access)
{
    r->relocs[r->reloc_count++]=(struct le2d_reloc){r->word_count+1u,access,id,1,offset};state(r,reg,0);
}
int lp_build(const struct le2d_frame *f,const struct lt_binding *b,size_t n,struct lt_packet *p)
{
    static const uint32_t reset[]={0x1208,0x1218,0x121c,0x1220,0x1224,0x126c,0x1278,0x127c,0x1280,
        0x12b4,0x12b8,0x12bc,0x12c4,0x12c8,0x12cc,0x12d0,0x12d4,0x12d8};
    struct le2d_record *r;uint32_t x;size_t i;int src=-1,dst=-1;
    if(!p)return -EINVAL;
    memset(p,0,sizeof(*p));if(check(f) || !b || n!=2)return -EINVAL;
    for(i=0;i<n;++i){if(b[i].generation!=1 || b[i].bytes!=LP_BO_BYTES || !b[i].handle)return -EINVAL;
        if(b[i].id==1)dst=(int)i;else if(b[i].id==2)src=(int)i;else return -EINVAL;}
    if(src<0 || dst<0 || src==dst || b[(size_t)src].handle==b[(size_t)dst].handle)return -EINVAL;
    r=&p->record;r->abi=LE2D_ABI;r->frame_id=1;r->scene_generation=1;
    state(r,0x380c,8);
    for(i=0;i<sizeof(reset)/sizeof(reset[0]);++i)state(r,reset[i],0);
    state(r,0x1204,LP_SOURCE_PITCH);state(r,0x120c,17u<<24);
    state(r,0x1210,0);state(r,0x1214,(LP_WIDTH<<16)|LP_HEIGHT);
    address(r,0x1200,2,LP_Y_OFF,LE2D_READ);address(r,0x1228,1,64,LE2D_READ|LE2D_WRITE);
    address(r,0x1284,2,LP_UV_OFF,LE2D_READ);state(r,0x1288,LP_SOURCE_PITCH);
    state(r,0x12980,LP_SOURCE_PITCH);state(r,0x129a0,LP_SOURCE_PITCH);
    state(r,0x122c,LP_HEIGHT*4u);state(r,0x1230,LP_HEIGHT);
    state(r,0x1234,0x2006);state(r,0x125c,0x0030ccccu);state(r,0x1260,0);
    state(r,0x1264,(LP_WIDTH<<16)|LP_HEIGHT);state(r,0x1268,255);
    state(r,0x1270,0);state(r,0x1274,0);state(r,0x12c0,0);
    state(r,0x12e8,0xffffffffu);state(r,0x12ec,0xffffffffu);
    state(r,0x1208,LP_WIDTH);state(r,0x12b8,LP_HEIGHT);state(r,0x12b4,LP_WIDTH);state(r,0x12bc,4);state(r,0x12d8,0);
    for(x=0;x<LP_HEIGHT;x+=16u){
        /* Source-backed16-pixel band; fixed no-mirror source1/dest0. */
        state(r,0x1210,x);state(r,0x1214,(LP_WIDTH<<16)|16u);
        r->words[r->word_count++]=0x20000100u;r->words[r->word_count++]=0;
        r->words[r->word_count++]=x;r->words[r->word_count++]=(LP_WIDTH<<16)|(x+16u);
        for(i=0;i<3;++i)state(r,0x0004,0);
    }
    state(r,0x380c,8);
    p->nr_bos=2;p->nr_relocs=3;
    p->bos[0]=(struct drm_etnaviv_gem_submit_bo){.handle=b[(size_t)src].handle,.flags=1,.presumed=0};
    p->bos[1]=(struct drm_etnaviv_gem_submit_bo){.handle=b[(size_t)dst].handle,.flags=3,.presumed=0};
    p->relocs[0]=(struct drm_etnaviv_gem_submit_reloc){188,0,LP_Y_OFF,0};
    p->relocs[1]=(struct drm_etnaviv_gem_submit_reloc){196,1,64,0};
    p->relocs[2]=(struct drm_etnaviv_gem_submit_reloc){204,0,LP_UV_OFF,0};
    return 0;
}
