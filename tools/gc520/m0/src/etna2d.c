/* SPDX-License-Identifier: MIT */
#include "internal.h"
#include <string.h>

static int rect_ok(struct le2d_rect r, uint32_t w, uint32_t h)
{
    return r.w && r.h && r.x < w && r.y < h && r.w <= w-r.x && r.h <= h-r.y;
}

enum le2d_status le2d_image_check(const struct le2d_image *im)
{
    uint32_t n, i;
    if (!im || !im->width || !im->height || im->width > LE2D_MAX_DIM ||
        im->height > LE2D_MAX_DIM || im->modifier) return LE2D_INVALID;
    if (im->format == LE2D_NV12) {
        if ((im->width | im->height) & 1u) return LE2D_INVALID;
        n=2;
    } else if (im->format == LE2D_XR24 || im->format == LE2D_AR24) n=1;
    else return LE2D_UNSUPPORTED;
    if (im->plane_count != n) return LE2D_INVALID;
    for (i=0; i<n; ++i) {
        const struct le2d_plane *p=&im->planes[i];
        uint32_t rows=i ? im->height/2 : im->height;
        uint32_t row=im->format==LE2D_NV12 ? im->width : im->width*4;
        uint64_t span;
        if (!p->storage_id || !p->generation || !p->bytes || p->bytes>LE2D_MAX_STORAGE ||
            p->offset>p->bytes || p->stride<row || p->stride>0x3ffffu) return LE2D_INVALID;
        span=(uint64_t)(rows-1)*p->stride+row;
        if (span>p->bytes-p->offset) return LE2D_INVALID;
    }
    if (n==2 && im->planes[0].storage_id==im->planes[1].storage_id) {
        const struct le2d_plane *a=&im->planes[0], *b=&im->planes[1];
        uint64_t aspan=(uint64_t)(im->height-1)*a->stride+im->width;
        uint64_t bspan=(uint64_t)(im->height/2-1)*b->stride+im->width;
        if (a->generation!=b->generation || a->bytes!=b->bytes ||
            (a->offset<b->offset+bspan && b->offset<a->offset+aspan)) return LE2D_INVALID;
    }
    return LE2D_OK;
}

enum le2d_status le2d_op_check(const struct le2d_image *target, const struct le2d_op *op)
{
    enum le2d_status s=le2d_image_check(target);
    uint32_t i;
    if (s!=LE2D_OK) return s;
    if (!op || target->format==LE2D_NV12 || !rect_ok(op->dst,target->width,target->height) ||
        !rect_ok(op->clip,target->width,target->height) || op->opacity>255u) return LE2D_INVALID;
    if (op->kind==LE2D_CLEAR) return op->opacity==255 && !op->rotation &&
        op->color==LE2D_RGB ? LE2D_OK : LE2D_UNSUPPORTED;
    if (op->kind<LE2D_COPY || op->kind>LE2D_SCALE) return LE2D_UNSUPPORTED;
    s=le2d_image_check(&op->source);
    if (s!=LE2D_OK) return s;
    if (!rect_ok(op->src,op->source.width,op->source.height)) return LE2D_INVALID;
    for (i=0;i<op->source.plane_count;++i)
        if (op->source.planes[i].storage_id==target->planes[0].storage_id) return LE2D_ALIAS;
    if (op->source.format==LE2D_NV12) {
        if (op->kind!=LE2D_CSC || op->rotation ||
            ((op->src.x|op->src.y|op->src.w|op->src.h)&1u) ||
            (op->color!=LE2D_BT601_LIMITED && op->color!=LE2D_BT709_LIMITED)) return LE2D_UNSUPPORTED;
    } else if (op->kind==LE2D_CSC || op->color!=LE2D_RGB) return LE2D_UNSUPPORTED;
    if (op->kind==LE2D_ROTATE) {
        if (op->rotation!=0 && op->rotation!=90 && op->rotation!=180 && op->rotation!=270) return LE2D_UNSUPPORTED;
        if ((op->rotation==90 || op->rotation==270) ?
            (op->dst.w!=op->src.h || op->dst.h!=op->src.w) :
            (op->dst.w!=op->src.w || op->dst.h!=op->src.h)) return LE2D_INVALID;
    } else {
        if (op->rotation) return LE2D_UNSUPPORTED;
        if (op->kind!=LE2D_SCALE && (op->dst.w!=op->src.w || op->dst.h!=op->src.h)) return LE2D_INVALID;
    }
    if (op->kind!=LE2D_OVER && op->opacity!=255) return LE2D_UNSUPPORTED;
    if (op->kind==LE2D_OVER && op->source.format!=LE2D_AR24) return LE2D_UNSUPPORTED;
    return LE2D_OK;
}

enum le2d_status le2d_validate(const struct le2d_frame *f, struct le2d_decline *why)
{
    enum le2d_status s;
    uint32_t i=0;
    if (why) *why=(struct le2d_decline){0,LE2D_OK};
    if (!f || f->abi!=LE2D_ABI || !f->frame_id || !f->scene_generation ||
        !f->op_count || f->op_count>LE2D_MAX_OPS) {s=LE2D_INVALID;goto fail;}
    s=le2d_image_check(&f->target);
    if (s!=LE2D_OK) goto fail;
    if (f->target.format==LE2D_NV12) {s=LE2D_UNSUPPORTED;goto fail;}
    if (f->target.planes[0].stride%32 || f->target.planes[0].offset%64) {s=LE2D_UNSUPPORTED;goto fail;}
    for (i=0;i<f->op_count;++i) {
        const struct le2d_op *op=&f->ops[i];
        uint32_t j,p,q;
        s=le2d_op_check(&f->target,op);
        if (s!=LE2D_OK) goto fail;
        /* A reference oracle for a family is NOT evidence of its packet semantics. */
        if ((op->kind!=LE2D_CLEAR && op->kind!=LE2D_COPY && op->kind!=LE2D_OVER) || op->rotation ||
            op->opacity!=255 || op->color!=LE2D_RGB) {s=LE2D_UNSUPPORTED;goto fail;}
        if (op->kind==LE2D_OVER && (op->source.format!=LE2D_AR24 ||
            f->target.format!=LE2D_AR24)) {s=LE2D_UNSUPPORTED;goto fail;}
        if (op->kind!=LE2D_CLEAR && (op->source.format!=f->target.format ||
            op->source.planes[0].stride%32 || op->source.planes[0].offset%64)) {s=LE2D_UNSUPPORTED;goto fail;}
        if(op->kind!=LE2D_CLEAR)for(j=0;j<i;++j){
            const struct le2d_op *previous=&f->ops[j];
            if(previous->kind==LE2D_CLEAR)continue;
            for(p=0;p<op->source.plane_count;++p)for(q=0;q<previous->source.plane_count;++q){
                const struct le2d_plane *a=&op->source.planes[p],*b=&previous->source.planes[q];
                if(a->storage_id==b->storage_id && a->generation==b->generation && a->bytes!=b->bytes){
                    s=LE2D_INVALID;goto fail;
                }
            }
        }
    }
    return LE2D_OK;
fail:
    if (why) *why=(struct le2d_decline){i,s};
    return s;
}

/* Register addresses/field layout from Etnaviv's state_2d database and the
 * pinned libdrm 2D example; this is a recorder, never a submit implementation.
 * Every address word is zero until a FUTURE reviewed BO-relocation adapter. */
static void state(struct le2d_record *r, uint32_t reg, uint32_t val)
{
    r->words[r->word_count++]=0x08010000u|(reg>>2);
    r->words[r->word_count++]=val;
}
static void address(struct le2d_record *r, uint32_t reg, struct le2d_plane p, uint32_t access)
{
    struct le2d_reloc x={r->word_count+1,access,p.storage_id,p.generation,p.offset};
    state(r,reg,0);r->relocs[r->reloc_count++]=x;
}
static uint32_t xy(uint32_t x,uint32_t y) {return x|(y<<16);}

enum le2d_status le2d_encode(const struct le2d_frame *f, struct le2d_record *r, struct le2d_decline *why)
{
    enum le2d_status s;
    uint32_t i;
    if (!r) return LE2D_INVALID;
    memset(r,0,sizeof(*r));
    s=le2d_validate(f,why);
    if (s!=LE2D_OK) return s;
    /* Each op emits <=100 words and <=2 relocations; preflight capacity before
     * writing anything, even if future constants grow. */
    if (f->op_count>LE2D_MAX_WORDS/100 || f->op_count>LE2D_MAX_RELOCS/2) return LE2D_CAPACITY;
    r->abi=LE2D_ABI;r->frame_id=f->frame_id;r->scene_generation=f->scene_generation;
    for (i=0;i<f->op_count;++i) {
        const struct le2d_op *op=&f->ops[i];
        uint32_t format=f->target.format==LE2D_AR24 ? 6u : 5u;
        uint32_t reset[]={0x1208,0x1218,0x121c,0x1220,0x1224,0x126c,0x1278,
                          0x127c,0x1280,0x12b4,0x12b8,0x12bc,0x12c4,0x12c8,
                          0x12cc,0x12d0,0x12d4,0x12d8};
        size_t j;
        for(j=0;j<sizeof(reset)/sizeof(reset[0]);++j)state(r,reset[j],0);
        state(r,0x1204,op->kind!=LE2D_CLEAR ? op->source.planes[0].stride:0);
        state(r,0x120c,op->kind!=LE2D_CLEAR ? format<<24:0);
        state(r,0x1210,op->kind!=LE2D_CLEAR ? xy(op->src.x,op->src.y):0);
        state(r,0x1214,op->kind!=LE2D_CLEAR ? xy(op->src.w,op->src.h):0);
        if(op->kind!=LE2D_CLEAR)address(r,0x1200,op->source.planes[0],LE2D_READ);
        address(r,0x1228,f->target.planes[0],LE2D_READ|LE2D_WRITE);
        state(r,0x122c,f->target.planes[0].stride);
        state(r,0x1230,0);
        state(r,0x1234,format|(op->kind!=LE2D_CLEAR ? 0x2000u:0));
        state(r,0x125c,0x0030ccccu);
        state(r,0x1260,xy(op->clip.x,op->clip.y));
        state(r,0x1264,xy(op->clip.x+op->clip.w,op->clip.y+op->clip.h));
        state(r,0x1268,0xffu);
        state(r,0x1270,op->argb);state(r,0x1274,op->argb);
        state(r,0x12c0,op->argb);
        state(r,0x12e8,0xffffffffu);state(r,0x12ec,0xffffffffu);
        if(op->kind==LE2D_OVER){
            /* xf86-video-armada f6e3128: PictOpOver ONE/INVERSED,
             * etnaviv_set_blend PE20 disables all color multiplication.
             * No source/destination alpha substitution or global opacity. */
            state(r,0x127c,1u);
            state(r,0x1280,0x31000000u);
        }
        r->words[r->word_count++]=0x20000100u;
        r->words[r->word_count++]=0;
        r->words[r->word_count++]=xy(op->dst.x,op->dst.y);
        r->words[r->word_count++]=xy(op->dst.x+op->dst.w,op->dst.y+op->dst.h);
        state(r,0x380c,8u); /* GL_FLUSH_CACHE_PE2D */
    }
    return LE2D_OK;
}

const char *le2d_status_name(enum le2d_status s)
{
    switch(s) {
    case LE2D_OK:return "ok";case LE2D_INVALID:return "invalid";
    case LE2D_UNSUPPORTED:return "unsupported";case LE2D_CAPACITY:return "capacity";
    case LE2D_ALIAS:return "alias";
    }
    return "unknown";
}
