/* SPDX-License-Identifier: MIT */
#include "stream.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"FAIL line%d: %s\n",__LINE__,#x);return 1;}}while(0)
struct fake { unsigned calls,finishes,now_calls;int at,mode,complete_arg,finish_error,clock_at,backwards,overflow,expires; };
static void good(struct ls_record *f,uint32_t i)
{
    struct ld_result *r=&f->result;static const uint32_t words[]={0xe02c7eca,0xe9399eff,0xfe1fb2db,0xceff0080,0x10000005,0,0x20000,0,0,0,0,0,0};
    memset(f,0,sizeof(*f));f->index=i;f->generation=(uint64_t)i+1;f->pts=ls_predictions[i].pts;
    memcpy(f->source_sha,ls_predictions[i].source_sha,65);f->metadata_width=1088;f->metadata_height=1920;
    r->state=LT_RETIRED;r->fence_checked=r->fence_status=r->pixel_match=r->source_unchanged=1;
    r->stage=22;r->submit_attempts=r->prime_imports=r->owned_allocations=r->target_mappings=1;
    r->source_reads=2;r->packet_words=1774;r->bands=120;r->bytes_compared=11408896;
    r->source_crc32=ls_predictions[i].source_crc;r->target_crc32=ls_predictions[i].target_crc;
    r->model=0x520;r->revision=0x5341;r->product=0x5202;r->core=2;memcpy(r->features,words,sizeof(words));
    r->source=(struct ld_source){.generation=1,.fd_bytes=3657728,.memory_bytes=3655712,.offset={0,2088960},
      .storage_device=10,.storage_inode=100u+i%8u,.fourcc=LD_NV12,.width=1080,.height=1920,.pitch={1088,1088},
      .plane_count=2,.memory_count=1,.crop_width=1080,.crop_height=1920,.fd=40,.dmabuf=1,.producer_complete=1,
      .lease_held=1,.explicit_colorimetry=1,.bt601_limited=1,.progressive=1,.square_pixels=1,.linear_caps=1};
}
static int frame(void *user,uint32_t i,struct ls_record *out)
{
    struct fake *f=user;if(i!=f->calls)return -EPROTO;++f->calls;good(out,i);
    if(f->mode==20)out->result.source.storage_inode=100u+i;
    if((int)i!=f->at)return 0;
    switch(f->mode){case 1:out->result.state=LT_FAILED;out->result.error=-EIO;out->result.submit_attempts=0;return -EIO;
    case 2:out->result.state=LT_QUARANTINED;out->result.error=-ETIMEDOUT;out->result.fence_checked=0;return -ETIMEDOUT;
    case 3:out->pts++;break;case 4:out->generation--;break;case 5:out->result.target_crc32^=1;break;
    case 6:out->source_sha[0]^=1;break;case 7:out->result.source.bt601_limited=0;break;
    case 8:out->result.cleanup_error=-EIO;break;case 9:out->result.source_unchanged=0;break;
    case 10:out->result.state=LT_INFLIGHT;return -EIO;case 11:out->result.fence_status=0;break;
    case 12:out->result.submit_attempts=2;break;case 13:out->result.features[6]^=1;break;
    case 14:out->result.source_reads=1;break;case 15:out->metadata_width=1920;break;
    default:break;}
    return 0;
}
static int finish(void *user,int complete)
{struct fake *f=user;++f->finishes;f->complete_arg=complete;return f->finish_error;}
static int now(void *user,uint64_t *out)
{
    struct fake *f=user;++f->now_calls;
    if((int)f->now_calls==f->clock_at)return -EIO;
    *out=f->overflow?UINT64_MAX-1u:1000000000ull+(uint64_t)f->now_calls*1000000u;
    if(f->backwards==1 && f->now_calls==2)*out=1;
    if(f->backwards==2 && f->now_calls==3)*out=1001500000ull;
    if(f->expires && f->now_calls==2)*out=40000000000ull;
    return 0;
}
static int tests(void)
{
    struct ls_result *r=calloc(1,sizeof(*r));struct fake f={0};struct ls_ops ops={&f,frame,finish,now};
    CHECK(r!=NULL);f.at=-1;CHECK(!ls_run(&ops,r));
    CHECK(r->state==LT_RETIRED && r->verified==32 && r->attempted==32 && r->reused==24 && r->unique_storage==8);
    CHECK(r->bytes_compared==365084672ull && f.finishes==1 && f.complete_arg==1 && f.calls==32);
    CHECK(ls_run(&ops,r)==-EALREADY && f.calls==32 && f.finishes==1);
    for(unsigned at=0;at<LS_COUNT;++at)for(int mode=1;mode<=15;++mode){
        memset(&f,0,sizeof(f));memset(r,0,sizeof(*r));f.at=(int)at;f.mode=mode;
        CHECK(ls_run(&ops,r)!=0 && r->verified==at && r->attempted==at+1u && f.calls==at+1u);
        if(mode==2 || mode==10 || mode==11 || mode==12)CHECK(r->state==LT_QUARANTINED && !f.finishes);
        else CHECK(r->state==LT_FAILED && f.finishes==1 && !f.complete_arg);
        CHECK(ls_run(&ops,r)==-EALREADY && f.calls==at+1u);
    }
    memset(&f,0,sizeof(f));memset(r,0,sizeof(*r));f.at=-1;f.mode=20;
    CHECK(ls_run(&ops,r)==-ENODATA && r->verified==32 && !r->reused && r->unique_storage==32 && f.complete_arg==1);
    for(int at=1;at<=33;++at){memset(&f,0,sizeof(f));memset(r,0,sizeof(*r));f.at=-1;f.clock_at=at;
        CHECK(ls_run(&ops,r)==-EIO && f.finishes==1 && r->state==LT_FAILED && f.calls<=32);}
    memset(&f,0,sizeof(f));memset(r,0,sizeof(*r));f.at=-1;f.finish_error=-EIO;
    CHECK(ls_run(&ops,r)==-EIO && r->verified==32 && r->cleanup_error==-EIO && f.finishes==1);
    memset(&f,0,sizeof(f));memset(r,0,sizeof(*r));f.at=-1;f.backwards=1;
    CHECK(ls_run(&ops,r)==-EPROTO && f.calls==1 && f.finishes==1);
    memset(&f,0,sizeof(f));memset(r,0,sizeof(*r));f.at=-1;f.backwards=2;
    CHECK(ls_run(&ops,r)==-EPROTO && f.calls==2 && f.finishes==1);
    memset(&f,0,sizeof(f));memset(r,0,sizeof(*r));f.at=-1;f.expires=1;
    CHECK(ls_run(&ops,r)==-ETIMEDOUT && f.calls==1 && f.finishes==1);
    memset(&f,0,sizeof(f));memset(r,0,sizeof(*r));f.overflow=1;
    CHECK(ls_run(&ops,r)==-EOVERFLOW && !f.calls && f.finishes==1);
    free(r);return 0;
}
static uint32_t crc(const uint8_t *p,size_t size)
{
    uint32_t t[256],c=UINT32_MAX;
    for(unsigned i=0;i<256;++i){uint32_t n=i;for(unsigned j=0;j<8;++j)n=(n>>1)^((n&1u)?0xedb88320u:0u);t[i]=n;}
    for(size_t i=0;i<size;++i)c=(c>>8)^t[(c^p[i])&255u];
    return ~c;
}
int main(int argc,char **argv)
{
    if(argc==2 && !strcmp(argv[1],"--references-stdin")){
        uint8_t *source=malloc(LD_PACKED_BYTES),*target=malloc(LP_BO_BYTES);int e=0;
        if(!source || !target){free(source);free(target);return 2;}
        for(unsigned i=0;i<LS_COUNT;++i)if(fread(source,1,LD_PACKED_BYTES,stdin)!=LD_PACKED_BYTES ||
            crc(source,LD_PACKED_BYTES)!=ls_predictions[i].source_crc || ld_reference(source,LD_PACKED_BYTES,target,LP_BO_BYTES) ||
            crc(target,LP_BO_BYTES)!=ls_predictions[i].target_crc){e=1;break;}
        if(!e && fgetc(stdin)!=EOF)e=1;
        free(source);free(target);
        if(!e)puts("{\"reference_frames\":32,\"pass\":true,\"device_execution\":false}");
        return e;
    }
    if(argc!=1)return 2;
    if(tests())return 1;
    printf("{\"pass\":true,\"assertions\":%u,\"device_execution\":false,\"actual_decoder_or_UAPI_executed\":false}\n",checks);return 0;
}
