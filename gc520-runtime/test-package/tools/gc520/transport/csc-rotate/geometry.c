/* SPDX-License-Identifier: MIT */
#include "csc.h"
#include <errno.h>
#include <string.h>
static int rect(struct le2d_rect r,uint32_t w,uint32_t h)
{return !r.x && !r.y && r.w==w && r.h==h;}
static int plane(const struct le2d_plane *p,uint64_t id,uint64_t offset,uint32_t pitch)
{return p->storage_id==id && p->generation==1 && p->bytes==4096 && p->offset==offset && p->stride==pitch;}
static int check(const struct le2d_frame *f)
{
    const struct le2d_op *o;
    if(!f || f->abi!=LE2D_ABI || f->frame_id!=1 || f->scene_generation!=1 || f->op_count!=1)return -EINVAL;
    o=&f->ops[0];
    return f->target.format==LE2D_AR24 && f->target.width==16 && f->target.height==32 && !f->target.modifier &&
        f->target.plane_count==1 && plane(&f->target.planes[0],1,64,64) &&
        o->source.format==LE2D_NV12 && o->source.width==32 && o->source.height==16 && !o->source.modifier &&
        o->source.plane_count==2 && plane(&o->source.planes[0],2,256,64) && plane(&o->source.planes[1],2,2048,64) &&
        o->kind==LE2D_CSC && o->rotation==270 && o->opacity==255 && o->color==LE2D_BT601_LIMITED && !o->argb &&
        rect(o->src,32,16) && rect(o->dst,16,32) && rect(o->clip,16,32)?0:-EINVAL;
}
static uint8_t channel(int n)
{return (uint8_t)(n<=0?0:n>=255*256?255:n/256);}
static int limited(uint8_t n,int lo,int hi)
{return (int)n<lo?lo:(int)n>hi?hi:(int)n;}
static uint32_t next(uint32_t *v)
{*v^=*v<<13;*v^=*v>>17;*v^=*v<<5;return *v;}
int lc_fixture(struct lt_fixture *f)
{
    /* New deterministic asymmetric512pixel source; no newresult selected it.
     * CPU inverseCCW versus independent Python forward mapping. */
    static const uint8_t corner[4][3]={{81,90,240},{145,54,34},{41,240,110},{210,16,146}};
    struct le2d_op *o;uint32_t cx,cy,dx,dy,x,y,seed=0x43435234u,i;
    if(!f)return -EINVAL;
    memset(f,0,sizeof(*f));memset(f->source,0x5a,4096);memset(f->initial,0xa5,4096);
    for(cy=0;cy<8;++cy)for(cx=0;cx<16;++cx){
        uint32_t uv=2048u+cy*64u+2u*cx;
        f->source[uv]=(uint8_t)next(&seed);f->source[uv+1u]=(uint8_t)next(&seed);
        for(dy=0;dy<2;++dy)for(dx=0;dx<2;++dx)f->source[256u+(2u*cy+dy)*64u+2u*cx+dx]=(uint8_t)next(&seed);
    }
    for(i=0;i<4;++i){uint32_t xx=i%2u?15u:0u,yy=i/2u?7u:0u;
        f->source[2048u+yy*64u+xx*2u]=corner[i][1];f->source[2049u+yy*64u+xx*2u]=corner[i][2];
        for(dy=0;dy<2;++dy)for(dx=0;dx<2;++dx)f->source[256u+(yy*2u+dy)*64u+xx*2u+dx]=corner[i][0];
    }
    f->frame.abi=LE2D_ABI;f->frame.frame_id=1;f->frame.scene_generation=1;f->frame.op_count=1;
    f->frame.target=(struct le2d_image){.format=LE2D_AR24,.width=16,.height=32,.plane_count=1,
        .planes={{.storage_id=1,.generation=1,.bytes=4096,.offset=64,.stride=64}}};
    o=&f->frame.ops[0];o->kind=LE2D_CSC;o->rotation=270;o->color=LE2D_BT601_LIMITED;o->opacity=255;
    o->source=(struct le2d_image){.format=LE2D_NV12,.width=32,.height=16,.plane_count=2,
        .planes={{.storage_id=2,.generation=1,.bytes=4096,.offset=256,.stride=64},
                 {.storage_id=2,.generation=1,.bytes=4096,.offset=2048,.stride=64}}};
    o->src=(struct le2d_rect){0,0,32,16};o->dst=o->clip=(struct le2d_rect){0,0,16,32};
    memcpy(f->expected,f->initial,4096);
    for(y=0;y<32;++y)for(x=0;x<16;++x){
        uint32_t sx=31u-y,sy=x,uv=2048u+(sy/2u)*64u+(sx&~1u),at=64u+y*64u+x*4u;
        int cc=limited(f->source[256u+sy*64u+sx],16,235)-16,dd=limited(f->source[uv],16,240)-128,ee=limited(f->source[uv+1u],16,240)-128;
        f->expected[at]=channel(298*cc+519*dd+128);f->expected[at+1u]=channel(298*cc-101*dd-209*ee+128);
        f->expected[at+2u]=channel(298*cc+410*ee+128);f->expected[at+3u]=255;
    }
    return 0;
}
static void state(struct le2d_record *r,uint32_t reg,uint32_t value)
{r->words[r->word_count++]=0x08010000u|(reg>>2);r->words[r->word_count++]=value;}
static void address(struct le2d_record *r,uint32_t reg,uint64_t id,uint64_t offset,uint32_t access)
{r->relocs[r->reloc_count++]=(struct le2d_reloc){r->word_count+1u,access,id,1,offset};state(r,reg,0);}
int lc_build(const struct le2d_frame *f,const struct lt_binding *b,size_t n,struct lt_packet *p)
{
    static const uint32_t reset[]={0x1208,0x1218,0x121c,0x1220,0x1224,0x126c,0x1278,0x127c,0x1280,
        0x12b4,0x12b8,0x12bc,0x12c4,0x12c8,0x12cc,0x12d0,0x12d4,0x12d8};
    struct le2d_record *r;size_t i;int src=-1,dst=-1;
    if(!p)return -EINVAL;
    memset(p,0,sizeof(*p));if(check(f) || !b || n!=2)return -EINVAL;
    for(i=0;i<n;++i){if(b[i].generation!=1 || b[i].bytes!=4096 || !b[i].handle)return -EINVAL;
        if(b[i].id==1)dst=(int)i;else if(b[i].id==2)src=(int)i;else return -EINVAL;}
    if(src<0 || dst<0 || src==dst || b[(size_t)src].handle==b[(size_t)dst].handle)return -EINVAL;
    r=&p->record;r->abi=LE2D_ABI;r->frame_id=1;r->scene_generation=1;
    state(r,0x380c,8);
    for(i=0;i<sizeof(reset)/sizeof(reset[0]);++i)state(r,reset[i],0);
    state(r,0x1204,64);state(r,0x120c,17u<<24);state(r,0x1210,0);state(r,0x1214,0x00200010);
    address(r,0x1200,2,256,LE2D_READ);address(r,0x1228,1,64,LE2D_READ|LE2D_WRITE);
    address(r,0x1284,2,2048,LE2D_READ);state(r,0x1288,64);
    /* Vendor-observed per-source pitch/factor states, factorY=UV=1 for NV12. */
    state(r,0x12980,64);state(r,0x129a0,64);
    state(r,0x122c,64);state(r,0x1230,16);state(r,0x1234,0x2006);state(r,0x125c,0x0030cccc);
    state(r,0x1260,0);state(r,0x1264,0x00200010);state(r,0x1268,255);
    state(r,0x1270,0);state(r,0x1274,0);state(r,0x12c0,0);
    state(r,0x12e8,0xffffffff);state(r,0x12ec,0xffffffff);
    state(r,0x1208,32);state(r,0x12b8,16);state(r,0x12b4,32);state(r,0x12bc,4);
    /* Source-backed unblended normal601/UV path: no forced CSC/blend override,
     * mode/mask fields explicitly owned. Joint CSC+rotation remains unproven. */
    state(r,0x12d8,0);
    r->words[r->word_count++]=0x20000100;r->words[r->word_count++]=0;
    r->words[r->word_count++]=0;r->words[r->word_count++]=0x00200010;
    for(i=0;i<3;++i)state(r,4,0);
    state(r,0x380c,8);
    p->nr_bos=2;p->nr_relocs=3;
    p->bos[0]=(struct drm_etnaviv_gem_submit_bo){.handle=b[(size_t)src].handle,.flags=1,.presumed=0};
    p->bos[1]=(struct drm_etnaviv_gem_submit_bo){.handle=b[(size_t)dst].handle,.flags=3,.presumed=0};
    p->relocs[0]=(struct drm_etnaviv_gem_submit_reloc){188,0,256,0};
    p->relocs[1]=(struct drm_etnaviv_gem_submit_reloc){196,1,64,0};
    p->relocs[2]=(struct drm_etnaviv_gem_submit_reloc){204,0,2048,0};
    return 0;
}
