/* SPDX-License-Identifier: MIT */
/* ONE experimental fixed geometry. Source-mapped fields from public rnndb and
 * static vendor observations; no vendor source/instruction sequence copied.
 * A passing host oracle does not qualify this packet on silicon. */
#include "le2d_transport.h"
#include <errno.h>
#include <string.h>
static int rect_eq(struct le2d_rect a,uint32_t w,uint32_t h)
{return a.x==0 && a.y==0 && a.w==w && a.h==h;}
static int img_eq(const struct le2d_image *i,uint64_t id,uint32_t w,uint32_t h,uint32_t stride)
{
    const struct le2d_plane *p=&i->planes[0];
    return i->format==LE2D_AR24 && i->width==w && i->height==h && !i->modifier && i->plane_count==1 &&
        p->storage_id==id && p->generation==1 && p->bytes==LT_BO_BYTES && p->offset==64 && p->stride==stride;
}
int lt_rotation_check(const struct le2d_frame *f)
{
    const struct le2d_op *o;
    if(!f || f->abi!=LE2D_ABI || f->frame_id!=1 || f->scene_generation!=1 || f->op_count!=1)return -EINVAL;
    o=&f->ops[0];
    if(!img_eq(&f->target,1,16,8,64) || !img_eq(&o->source,2,8,16,32) ||
       o->kind!=LE2D_ROTATE || o->rotation!=270 || o->opacity!=255 || o->color!=LE2D_RGB || o->argb ||
       !rect_eq(o->src,8,16) || !rect_eq(o->dst,16,8) || !rect_eq(o->clip,16,8))return -EINVAL;
    return 0;
}
int lt_rotation_fixture(struct lt_fixture *f)
{
    struct le2d_op *o;uint32_t x,y;struct le2d_ram src,dst;
    if(!f)return -EINVAL;
    memset(f,0,sizeof(*f));memset(f->initial,0xa5,sizeof(f->initial));memset(f->source,0x5a,sizeof(f->source));
    for(y=0;y<16;++y)for(x=0;x<8;++x){
        size_t at=64u+(size_t)y*32u+(size_t)x*4u;
        f->source[at]=(uint8_t)(x*11u+y*7u);f->source[at+1u]=(uint8_t)(y*17u+x*3u);
        f->source[at+2u]=(uint8_t)(x*29u+y*13u);f->source[at+3u]=255;
    }
    { static const uint32_t corner[]={0xff0000ffu,0xff00ff00u,0xffff0000u,0xffffff00u};unsigned i;
      for(i=0;i<4;++i){size_t at=64u+(i/2u?15u:0u)*32u+(i%2u?7u:0u)*4u;uint32_t c=corner[i];
        f->source[at]=(uint8_t)c;f->source[at+1u]=(uint8_t)(c>>8);
        f->source[at+2u]=(uint8_t)(c>>16);f->source[at+3u]=(uint8_t)(c>>24);}
    }
    f->frame.abi=LE2D_ABI;f->frame.frame_id=1;f->frame.scene_generation=1;f->frame.op_count=1;
    f->frame.target=(struct le2d_image){.format=LE2D_AR24,.width=16,.height=8,.plane_count=1,
        .planes={{.storage_id=1,.generation=1,.bytes=LT_BO_BYTES,.offset=64,.stride=64}}};
    o=&f->frame.ops[0];o->kind=LE2D_ROTATE;o->rotation=270;o->opacity=255;
    o->source=(struct le2d_image){.format=LE2D_AR24,.width=8,.height=16,.plane_count=1,
        .planes={{.storage_id=2,.generation=1,.bytes=LT_BO_BYTES,.offset=64,.stride=32}}};
    o->src=(struct le2d_rect){0,0,8,16};o->dst=o->clip=(struct le2d_rect){0,0,16,8};
    memcpy(f->expected,f->initial,sizeof(f->expected));
    src=(struct le2d_ram){{f->source,NULL},{LT_BO_BYTES,0}};
    dst=(struct le2d_ram){{f->expected,NULL},{LT_BO_BYTES,0}};
    /* Existing M0 inverse CPU geometry only; its GPU encoder stays declined. */
    return le2d_reference(&f->frame.target,dst,o,src)==LE2D_OK?0:-EINVAL;
}
static void state(struct le2d_record *r,uint32_t reg,uint32_t value)
{r->words[r->word_count++]=0x08010000u|(reg>>2);r->words[r->word_count++]=value;}
static void address(struct le2d_record *r,uint32_t reg,uint64_t id,uint32_t access)
{
    r->relocs[r->reloc_count++]=(struct le2d_reloc){r->word_count+1u,access,id,1,64};
    state(r,reg,0); /* Kernel BO relocation; no physical/softpin address. */
}
int lt_rotation_encode(const struct le2d_frame *f,struct le2d_record *r)
{
    static const uint32_t reset[]={0x1208,0x1218,0x121c,0x1220,0x1224,0x126c,0x1278,
        0x127c,0x1280,0x12b4,0x12b8,0x12bc,0x12c4,0x12c8,0x12cc,0x12d0,0x12d4,0x12d8};
    size_t i;
    if(!r)return -EINVAL;
    memset(r,0,sizeof(*r));if(lt_rotation_check(f))return -EINVAL;
    r->abi=LE2D_ABI;r->frame_id=f->frame_id;r->scene_generation=f->scene_generation;
    state(r,0x380c,8); /* PE2D preflush, same known flush as COPY tail. */
    for(i=0;i<sizeof(reset)/sizeof(reset[0]);++i)state(r,reset[i],0);
    state(r,0x1204,32);state(r,0x120c,6u<<24); /* AR24, absolute source origin. */
    state(r,0x1210,0);state(r,0x1214,0x00080010u); /* Full ROTATED view16x8. */
    address(r,0x1200,2,LE2D_READ);address(r,0x1228,1,LE2D_READ|LE2D_WRITE);
    state(r,0x122c,64);state(r,0x1230,16); /* Physical target width. */
    state(r,0x1234,0x2006);state(r,0x125c,0x0030ccccu);
    state(r,0x1260,0);state(r,0x1264,0x00080010u);state(r,0x1268,255);
    state(r,0x1270,0);state(r,0x1274,0);state(r,0x12c0,0);
    state(r,0x12e8,0xffffffffu);state(r,0x12ec,0xffffffffu);
    /* Source physical8x16 -> logical16x8; destination physical16x8, angle0.
     * Register enum4, NOT the semantic angle270. Full masks0 explicitly own
     * both angle fields/mirrors; no vendor all-ones reserved-field literal. */
    state(r,0x1208,8);state(r,0x12b8,16);state(r,0x12b4,8);state(r,0x12bc,4);
    r->words[r->word_count++]=0x20000100u;r->words[r->word_count++]=0;
    r->words[r->word_count++]=0;r->words[r->word_count++]=0x00080010u;
    /* Three IDLE_STATE0 writes after the one draw: file-only vendor
     * worker0xa8288 / aligned band helper0xaab68, public register0x0004.
     * Preserve the observed padding; no GC320/rev5007-only stall path. */
    for(i=0;i<3;++i)state(r,0x0004,0);
    state(r,0x380c,8);
    return 0;
}
