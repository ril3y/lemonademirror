/* SPDX-License-Identifier: MIT */
#include "rotation.h"
#include <stdint.h>
#include <string.h>
static int image_valid(const struct le2d_image *i)
{
    const struct le2d_plane *p=&i->planes[0];
    uint64_t end;
    if(!i->width || !i->height || i->width>LE2D_MAX_DIM || i->height>LE2D_MAX_DIM ||
       !p->storage_id || !p->generation || !p->bytes || p->bytes>LE2D_MAX_STORAGE ||
       p->bytes>SIZE_MAX || p->offset%4u || p->stride%4u ||
       p->stride<(uint64_t)i->width*4u)return 0;
    end=(uint64_t)p->stride*i->height;
    /* Conservative: reserve complete last padded row, not just last pixel. */
    if(end>p->bytes || p->offset>p->bytes-end)return 0;
    return 1;
}
static int rect_valid(struct le2d_rect r,uint32_t w,uint32_t h)
{return r.w && r.h && r.x<=w && r.y<=h && r.w<=w-r.x && r.h<=h-r.y;}
enum le2d_status lr_plan_frame(const struct le2d_frame *f,struct lr_plan *out)
{
    struct lr_plan p={0};const struct le2d_op *o;uint32_t right,bottom;
    if(!out)return LE2D_INVALID;
    memset(out,0,sizeof(*out));
    if(!f || f->abi!=LE2D_ABI || !f->frame_id || !f->scene_generation || f->op_count!=1)return LE2D_INVALID;
    o=&f->ops[0];
    if(o->kind!=LE2D_ROTATE || (o->rotation!=LR_CLOCKWISE && o->rotation!=LR_COUNTERCLOCKWISE) ||
       o->opacity!=255 || o->color!=LE2D_RGB || o->argb ||
       o->source.format!=LE2D_AR24 || f->target.format!=LE2D_AR24 ||
       o->source.modifier || f->target.modifier ||
       o->source.plane_count!=1 || f->target.plane_count!=1)return LE2D_UNSUPPORTED;
    if(!image_valid(&o->source) || !image_valid(&f->target) ||
       !rect_valid(o->src,o->source.width,o->source.height) ||
       !rect_valid(o->dst,f->target.width,f->target.height) ||
       !rect_valid(o->clip,f->target.width,f->target.height))return LE2D_INVALID;
    if(o->source.planes[0].storage_id==f->target.planes[0].storage_id)return LE2D_ALIAS;
    if(o->dst.w!=o->src.h || o->dst.h!=o->src.w)return LE2D_UNSUPPORTED;
    p.source_rotated_width=o->source.height;p.source_rotated_height=o->source.width;
    p.rotated_crop_bounds.w=o->src.h;p.rotated_crop_bounds.h=o->src.w;
    if(o->rotation==LR_CLOCKWISE){
        p.rotated_crop_bounds.x=o->source.height-o->src.y-o->src.h;
        p.rotated_crop_bounds.y=o->src.x;
    }else{
        p.rotated_crop_bounds.x=o->src.y;
        p.rotated_crop_bounds.y=o->source.width-o->src.x-o->src.w;
    }
    p.writes.x=o->dst.x>o->clip.x?o->dst.x:o->clip.x;
    p.writes.y=o->dst.y>o->clip.y?o->dst.y:o->clip.y;
    right=o->dst.x+o->dst.w<o->clip.x+o->clip.w?o->dst.x+o->dst.w:o->clip.x+o->clip.w;
    bottom=o->dst.y+o->dst.h<o->clip.y+o->clip.h?o->dst.y+o->dst.h:o->clip.y+o->clip.h;
    p.writes.w=right>p.writes.x?right-p.writes.x:0;
    p.writes.h=bottom>p.writes.y?bottom-p.writes.y:0;
    *out=p;return LE2D_OK;
}
enum le2d_status lr_reference(const struct le2d_frame *f,const uint8_t *s,size_t sn,uint8_t *d,size_t dn)
{
    struct lr_plan p;const struct le2d_op *o;uint32_t x,y;uintptr_t sp,dp;
    enum le2d_status status=lr_plan_frame(f,&p);if(status!=LE2D_OK)return status;
    o=&f->ops[0];
    if(!s || !d || sn!=o->source.planes[0].bytes || dn!=f->target.planes[0].bytes)return LE2D_INVALID;
    sp=(uintptr_t)s;dp=(uintptr_t)d;
    if(sn>UINTPTR_MAX-sp || dn>UINTPTR_MAX-dp)return LE2D_INVALID;
    if(sp<dp+dn && dp<sp+sn)return LE2D_ALIAS;
    for(y=p.writes.y;y<p.writes.y+p.writes.h;++y){
        for(x=p.writes.x;x<p.writes.x+p.writes.w;++x){
            uint32_t rx=x-o->dst.x,ry=y-o->dst.y,sx,sy;size_t si,di;
            if(o->rotation==LR_CLOCKWISE){sx=ry;sy=o->src.h-1u-rx;}
            else{sx=o->src.w-1u-ry;sy=rx;}
            si=(size_t)o->source.planes[0].offset+(size_t)(o->src.y+sy)*o->source.planes[0].stride+(size_t)(o->src.x+sx)*4u;
            di=(size_t)f->target.planes[0].offset+(size_t)y*f->target.planes[0].stride+(size_t)x*4u;
            memcpy(d+di,s+si,4);
        }
    }
    return LE2D_OK;
}
enum le2d_status lr_encode_disabled(const struct le2d_frame *f,struct le2d_record *r)
{
    struct lr_plan p;enum le2d_status s;
    if(!r)return LE2D_INVALID;
    memset(r,0,sizeof(*r));s=lr_plan_frame(f,&p);
    return s==LE2D_OK?LE2D_UNSUPPORTED:s;
}
