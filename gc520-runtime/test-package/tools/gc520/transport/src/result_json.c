/* SPDX-License-Identifier: MIT */
/* Pure bounded serializer. No device/syscall/backend imports. */
#include "le2d_transport.h"
#include <stdio.h>
#include <errno.h>
#include <string.h>
int lt_result_json(char *out,size_t cap,uint32_t kind,const struct lt_result *r)
{
    static const char digits[]="0123456789abcdef";
    size_t pos=0;unsigned i,n;
    if(!out || !cap || !r)return -EINVAL;
    out[0]='\0';
    if(r->bytes_compared!=r->captured_bo_bytes[0]+r->captured_bo_bytes[1])return -EINVAL;
    if((r->captured_bo_bytes[0] || r->captured_bo_bytes[1]) &&
       (!r->fence_checked || r->fence_status!=1 ||
        (r->state!=LT_RETIRED && r->state!=LT_FAILED)))return -EINVAL;
    for(i=0;i<2;++i)
        if((r->captured_bo_bytes[i] && r->captured_bo_bytes[i]!=LT_BO_BYTES) ||
           r->bo_match[i]<-1 || r->bo_match[i]>1 ||
           (!r->captured_bo_bytes[i] && r->bo_match[i]!=-1) ||
           (r->captured_bo_bytes[i] && r->bo_match[i]==-1))return -EINVAL;
#define PRINT(...) do{int used=snprintf(out+pos,cap-pos,__VA_ARGS__);\
    if(used<0 || (size_t)used>=cap-pos){goto space;}pos+=(size_t)used;}while(0)
    PRINT("{\"case\":%u,\"core\":%u,\"state\":%u,\"error\":%d,\"cleanup_error\":%d,"
        "\"pixel_match\":%s,\"model\":%llu,\"revision\":%llu,\"product\":%llu,"
        "\"customer\":%llu,\"eco\":%llu,\"gpu_qualified\":false,\"scanout\":false,",
        kind,r->core,(unsigned)r->state,r->error,r->cleanup_error,r->pixel_match?"true":"false",
        (unsigned long long)r->model,(unsigned long long)r->revision,(unsigned long long)r->product,
        (unsigned long long)r->customer,(unsigned long long)r->eco);
    PRINT("\"bytes_compared\":%u,\"target_crc32\":%u,\"source_crc32\":%u,\"features\":[",r->bytes_compared,r->crc32[0],r->crc32[1]);
    for(i=0;i<13;++i)PRINT("%s%u",i?",":"",r->features[i]);
    PRINT("],\"fence_checked\":%s,\"fence_status\":%d,\"target_match\":%s,\"source_match\":%s,"
        "\"comparison_failed\":%s,\"readback_fini_error\":%d,\"target_capture_bytes\":%u,\"source_capture_bytes\":%u",
        r->fence_checked?"true":"false",r->fence_status,
        r->bo_match[0]<0?"null":r->bo_match[0]?"true":"false",
        r->bo_match[1]<0?"null":r->bo_match[1]?"true":"false",
        r->comparison_failed?"true":"false",r->readback_fini_error,r->captured_bo_bytes[0],r->captured_bo_bytes[1]);
    for(i=0;i<2;++i){
        PRINT(",\"actual_%s_hex\":",i?"source":"target");
        if(!r->captured_bo_bytes[i])PRINT("null");
        else{
            if(cap-pos<=LT_BO_BYTES*2u+2u)goto space;
            out[pos++]='"';
            for(n=0;n<LT_BO_BYTES;++n){out[pos++]=digits[r->actual[i][n]>>4];out[pos++]=digits[r->actual[i][n]&15u];}
            out[pos++]='"';out[pos]='\0';
        }
    }
    PRINT("}\n");
#undef PRINT
    return 0;
space:
    out[0]='\0';return -ENOSPC;
}

int lt_prime_result_json(char *out,size_t cap,const struct lt_context *c,const struct lt_result *r)
{
    static const char hex[]="0123456789abcdef";size_t n;unsigned i;int e;
    if(!c || (c->prime_role!=1 && c->prime_role!=2 && c->prime_role!=3) || c->prime_exports>1u || c->prime_imports>1u ||
       c->producer_initialized>1u || (c->prime_exports && !c->producer_initialized && c->prime_role!=3) ||
       (c->prime_imports && (!c->prime_exports || !c->producer_initialized)) || !r || r->state!=c->state ||
       (r->state==LT_RETIRED && (!c->prime_imports || !r->pixel_match)))return -EINVAL;
    if((c->producer_readback_bytes && (c->producer_readback_bytes!=LT_BO_BYTES || c->prime_role!=2 ||
       !r->fence_checked || r->fence_status!=1 || (r->state!=LT_RETIRED && r->state!=LT_FAILED))) ||
       (!c->producer_readback_bytes && c->producer_match!=-1) ||
       (c->producer_readback_bytes && (c->producer_match<0 || c->producer_match>1)) ||
       (r->state==LT_RETIRED && c->prime_role==2 && (c->producer_readback_bytes!=LT_BO_BYTES || c->producer_match!=1 || c->producer_fini_error)))return -EINVAL;
    if(r->state==LT_RETIRED && c->prime_role==3 &&
       (c->foreign_width!=64 || c->foreign_height!=64 || c->foreign_fourcc!=0x3231564eu ||
        c->foreign_pitch!=64 || c->foreign_sizeimage!=7200 || c->foreign_plane_bytes!=7200 || c->foreign_stage!=11 || c->foreign_buffers!=1 || c->foreign_sync_error ||
        c->foreign_write_start!=1 || c->foreign_write_end!=1 || c->foreign_read_start!=1 || c->foreign_read_end!=1))return -EINVAL;
    e=lt_result_json(out,cap,c->prime_role==1?LT_CASE_PRIME_COPY_SOURCE:c->prime_role==2?LT_CASE_PRIME_COPY_DESTINATION:LT_CASE_V4L2_COPY_SOURCE,r);if(e)return e;
    n=strlen(out);if(n<2u || out[n-2u]!='}')return -EINVAL;n-=2u;
#define ADD(...) do{int used=snprintf(out+n,cap-n,__VA_ARGS__);if(used<0 || (size_t)used>=cap-n)goto space;n+=(size_t)used;}while(0)
    ADD(",\"prime_scope\":\"%s\",\"prime_exports\":%u,\"prime_imports\":%u,\"producer_initialized\":%u,",c->prime_role==1?"same-device-cross-client-source":c->prime_role==2?"same-device-cross-client-destination":"foreign-v4l2-unqueued-source",c->prime_exports,c->prime_imports,c->producer_initialized);
    ADD("\"producer_readback_bytes\":%u,\"producer_crc32\":%u,\"producer_match\":%s,\"producer_fini_error\":%d,\"aggregate_readback_bytes\":%u,\"producer_actual_hex\":",c->producer_readback_bytes,c->producer_crc32,c->producer_match<0?"null":c->producer_match?"true":"false",c->producer_fini_error,r->bytes_compared+c->producer_readback_bytes);
    if(!c->producer_readback_bytes)ADD("null");
    else{
        if(cap-n<=LT_BO_BYTES*2u+2u)goto space;
        out[n++]='"';for(i=0;i<LT_BO_BYTES;++i){out[n++]=hex[c->producer_actual[i]>>4];out[n++]=hex[c->producer_actual[i]&15u];}
        out[n++]='"';out[n]='\0';
    }
    if(c->prime_role==3){
        if(c->foreign_stage>11u)goto space;
        ADD(",\"foreign_stage\":%u,\"format_attempts\":[",c->foreign_stage);
        for(i=0;i<2;++i){
            ADD("%s{\"type\":%u,\"width\":%u,\"height\":%u,\"fourcc\":%u,\"field\":%u,\"planes\":%u,\"pitch\":%u,\"sizeimage\":%u,\"error\":%d}",
                i?",":"",c->foreign_formats[i].type,c->foreign_formats[i].width,c->foreign_formats[i].height,
                c->foreign_formats[i].fourcc,c->foreign_formats[i].field,c->foreign_formats[i].planes,
                c->foreign_formats[i].pitch,c->foreign_formats[i].sizeimage,c->foreign_formats[i].error);
        }
        ADD("]");
        ADD(",\"foreign_allocator\":\"hantro-v4l2-vb2-dma-contig\",\"allocation_width\":%u,\"allocation_height\":%u,\"allocation_fourcc\":%u,\"allocation_pitch\":%u,\"allocation_sizeimage\":%u,\"allocation_plane_bytes\":%u,\"allocation_buffers\":%u,",c->foreign_width,c->foreign_height,c->foreign_fourcc,c->foreign_pitch,c->foreign_sizeimage,c->foreign_plane_bytes,c->foreign_buffers);
        ADD("\"arena_bytes\":4096,\"arena_format\":\"AR24\",\"decoder_started\":false,\"foreign_write_start\":%u,\"foreign_write_end\":%u,\"foreign_read_start\":%u,\"foreign_read_end\":%u,\"foreign_sync_error\":%d",c->foreign_write_start,c->foreign_write_end,c->foreign_read_start,c->foreign_read_end,c->foreign_sync_error);
    }
    ADD("}\n");
#undef ADD
    return 0;
space:out[0]='\0';return -ENOSPC;
}
