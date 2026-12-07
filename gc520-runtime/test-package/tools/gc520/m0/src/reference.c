/* SPDX-License-Identifier: MIT */
#include "internal.h"

static int ram_ok(const struct le2d_image *im,struct le2d_ram r)
{
    uint32_t i;
    for(i=0;i<im->plane_count;++i)
        if(!r.storage[i] || r.bytes[i]<im->planes[i].bytes) return 0;
    if(im->plane_count==2 && im->planes[0].storage_id==im->planes[1].storage_id &&
       (r.storage[0]!=r.storage[1] || r.bytes[0]!=r.bytes[1])) return 0;
    return 1;
}
static int overlap(const uint8_t *a,size_t an,const uint8_t *b,size_t bn)
{
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return x<=y ? y-x<an : x-y<bn;
}
static uint32_t rgb_get(const struct le2d_image *im,struct le2d_ram r,uint32_t x,uint32_t y)
{
    const uint8_t *p=r.storage[0]+im->planes[0].offset+(size_t)y*im->planes[0].stride+x*4u;
    uint32_t v=(uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
    return im->format==LE2D_XR24 ? v|0xff000000u:v;
}
static void rgb_put(const struct le2d_image *im,struct le2d_ram r,uint32_t x,uint32_t y,uint32_t v)
{
    uint8_t *p=r.storage[0]+im->planes[0].offset+(size_t)y*im->planes[0].stride+x*4u;
    if(im->format==LE2D_XR24)v|=0xff000000u;
    p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);p[2]=(uint8_t)(v>>16);p[3]=(uint8_t)(v>>24);
}
static uint32_t clamp_q8(int n)
{
    if(n<=0)return 0;
    if(n>=255*256)return 255;
    return (uint32_t)n/256u;
}
static uint32_t nv12_get(const struct le2d_image *im,struct le2d_ram r,
                         uint32_t x,uint32_t y,uint32_t color)
{
    const struct le2d_plane *yp=&im->planes[0],*uv=&im->planes[1];
    int c=(int)r.storage[0][yp->offset+(size_t)y*yp->stride+x]-16;
    size_t off=(size_t)uv->offset+(size_t)(y/2)*uv->stride+(x&~1u);
    int d=(int)r.storage[1][off]-128,e=(int)r.storage[1][off+1]-128;
    int red,green,blue;
    if(color==LE2D_BT709_LIMITED){red=298*c+459*e;green=298*c-55*d-136*e;blue=298*c+541*d;}
    else{red=298*c+409*e;green=298*c-100*d-208*e;blue=298*c+516*d;}
    return 0xff000000u|(clamp_q8(red+128)<<16)|(clamp_q8(green+128)<<8)|clamp_q8(blue+128);
}
static uint32_t over(uint32_t s,uint32_t d,uint32_t opacity)
{
    uint32_t a=(((s>>24)*opacity)+127)/255u,out=0,k;
    for(k=0;k<4;++k){
        uint32_t sc=((((s>>(k*8))&255u)*opacity)+127)/255u;
        uint32_t dc=(d>>(k*8))&255u;
        uint32_t v=sc+(dc*(255u-a)+127)/255u;
        if(v>255)v=255;
        out|=v<<(k*8);
    }
    return out;
}

enum le2d_status le2d_reference(const struct le2d_image *target,struct le2d_ram dst,
                               const struct le2d_op *op,struct le2d_ram src)
{
    enum le2d_status status=le2d_op_check(target,op);
    uint32_t x,y,x0,y0,x1,y1,i;
    if(status!=LE2D_OK)return status;
    if(!ram_ok(target,dst))return LE2D_INVALID;
    if(op->kind!=LE2D_CLEAR){
        if(!ram_ok(&op->source,src))return LE2D_INVALID;
        for(i=0;i<op->source.plane_count;++i)
            if(overlap(dst.storage[0],dst.bytes[0],src.storage[i],src.bytes[i]))return LE2D_ALIAS;
    }
    /* Validate premultiplied content before any target writes. */
    if(op->kind==LE2D_OVER){
        for(y=op->src.y;y<op->src.y+op->src.h;++y)
            for(x=op->src.x;x<op->src.x+op->src.w;++x){
                uint32_t v=rgb_get(&op->source,src,x,y),a=v>>24;
                if((v&255u)>a || ((v>>8)&255u)>a || ((v>>16)&255u)>a)return LE2D_INVALID;
            }
    }
    x0=op->dst.x>op->clip.x ? op->dst.x:op->clip.x;
    y0=op->dst.y>op->clip.y ? op->dst.y:op->clip.y;
    x1=op->dst.x+op->dst.w<op->clip.x+op->clip.w ? op->dst.x+op->dst.w:op->clip.x+op->clip.w;
    y1=op->dst.y+op->dst.h<op->clip.y+op->clip.h ? op->dst.y+op->dst.h:op->clip.y+op->clip.h;
    for(y=y0;y<y1;++y)for(x=x0;x<x1;++x){
        uint32_t sx=x-op->dst.x,sy=y-op->dst.y,v;
        if(op->kind==LE2D_CLEAR)v=op->argb;
        else{
            if(op->kind==LE2D_SCALE){sx=(uint32_t)((uint64_t)sx*op->src.w/op->dst.w);sy=(uint32_t)((uint64_t)sy*op->src.h/op->dst.h);}
            if(op->kind==LE2D_ROTATE){
                uint32_t dx=sx,dy=sy;
                if(op->rotation==90){sx=dy;sy=op->src.h-1-dx;}
                else if(op->rotation==180){sx=op->src.w-1-dx;sy=op->src.h-1-dy;}
                else if(op->rotation==270){sx=op->src.w-1-dy;sy=dx;}
            }
            sx+=op->src.x;sy+=op->src.y;
            v=op->kind==LE2D_CSC ? nv12_get(&op->source,src,sx,sy,op->color):rgb_get(&op->source,src,sx,sy);
            if(op->kind==LE2D_OVER)v=over(v,rgb_get(target,dst,x,y),op->opacity);
        }
        rgb_put(target,dst,x,y,v);
    }
    return LE2D_OK;
}
