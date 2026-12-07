/* SPDX-License-Identifier: MIT */
#include "decoded.h"
#include <errno.h>
#include <string.h>
static int span(uint64_t start,uint64_t bytes,uint64_t limit)
{return start<=limit && bytes<=limit-start;}
int ld_same_source(const struct ld_source *a,const struct ld_source *b)
{
    if(!a || !b)return 0;
#define SAME(field) if(a->field!=b->field)return 0
    SAME(generation);SAME(fd_bytes);SAME(memory_offset);SAME(memory_bytes);
    SAME(offset[0]);SAME(offset[1]);SAME(modifier);SAME(storage_device);SAME(storage_inode);
    SAME(fourcc);SAME(width);SAME(height);SAME(pitch[0]);SAME(pitch[1]);SAME(plane_count);SAME(memory_count);
    SAME(crop_x);SAME(crop_y);SAME(crop_width);SAME(crop_height);SAME(fd);SAME(dmabuf);
    SAME(producer_complete);SAME(lease_held);SAME(explicit_colorimetry);SAME(bt601_limited);
    SAME(progressive);SAME(square_pixels);SAME(linear_caps);
#undef SAME
    return 1;
}
int ld_validate(const struct ld_source *s)
{
    uint64_t end,ybytes=(uint64_t)1088u*1920u,uvbytes=(uint64_t)1088u*960u;
    if(!s || s->fd<0 || s->generation!=1u || !s->storage_inode || !s->dmabuf ||
       !s->producer_complete || !s->lease_held || !s->explicit_colorimetry ||
       !s->bt601_limited || !s->progressive || !s->square_pixels || !s->linear_caps ||
       s->fourcc!=LD_NV12 || s->modifier || s->width!=1080u || s->height!=1920u ||
       s->pitch[0]!=1088u || s->pitch[1]!=1088u || s->plane_count!=2u || s->memory_count!=1u ||
       s->crop_x || s->crop_y || s->crop_width!=1080u || s->crop_height!=1920u ||
       !s->fd_bytes || s->fd_bytes>LD_MAX_DMABUF_BYTES ||
       !span(s->memory_offset,s->memory_bytes,s->fd_bytes) ||
       (s->offset[0]&63u) || (s->offset[1]&63u))return -ENOTSUP;
    end=s->memory_offset+s->memory_bytes;
    if(s->offset[0]<s->memory_offset || !span(s->offset[0],ybytes,end) ||
       !span(s->offset[1],uvbytes,end) || s->offset[1]<s->offset[0]+ybytes)return -ENOTSUP;
    return 0;
}
int ld_build(const struct ld_source *s,uint32_t source_handle,uint32_t target_handle,struct lt_packet *p)
{
    struct le2d_frame f;struct lt_binding b[2];int e;
    if(!p)return -EINVAL;
    memset(p,0,sizeof(*p));
    if(ld_validate(s) || !source_handle || !target_handle || source_handle==target_handle)return -EINVAL;
    /* Reuse the exact qualified template. Its resource-size assertions apply
     * only while constructing that fixed template; ld_validate independently
     * proves the REAL imported object's complete plane ranges. Kernel BOs are
     * actual handles, never a CPU staging allocation. Only two relocation
     * offsets change. Pitch/physical size/all 1774 words stay byte-identical. */
    lp_frame(&f);
    b[0]=(struct lt_binding){1,1,LP_BO_BYTES,target_handle};
    b[1]=(struct lt_binding){2,1,LP_BO_BYTES,source_handle};
    e=lp_build(&f,b,2,p);if(e)return e;
    p->record.relocs[0].offset=s->offset[0];
    p->record.relocs[2].offset=s->offset[1];
    p->relocs[0].reloc_offset=(uint32_t)s->offset[0];
    p->relocs[2].reloc_offset=(uint32_t)s->offset[1];
    return 0;
}
static int clamp(int n,int lo,int hi){return n<lo?lo:n>hi?hi:n;}
int ld_reference(const uint8_t *src,size_t n,uint8_t *dst,size_t bytes)
{
    uint32_t x,y;
    if(!src || !dst || n!=LD_PACKED_BYTES || bytes!=LP_BO_BYTES)return -EINVAL;
    memset(dst,0xa5,bytes);
    for(y=0;y<1920u;++y)for(x=0;x<1080u;++x){
        uint32_t uv=1080u*1920u+(y/2u)*1080u+(x/2u)*2u;
        uint32_t at=64u+((1079u-x)*1920u+y)*4u;
        int c=clamp(src[y*1080u+x],16,235)-16,d=clamp(src[uv],16,240)-128;
        int e=clamp(src[uv+1u],16,240)-128;
        dst[at]=(uint8_t)(clamp(298*c+519*d+128,0,255*256)/256);
        dst[at+1u]=(uint8_t)(clamp(298*c-101*d-209*e+128,0,255*256)/256);
        dst[at+2u]=(uint8_t)(clamp(298*c+410*e+128,0,255*256)/256);
        dst[at+3u]=255;
    }
    return 0;
}
