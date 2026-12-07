/* SPDX-License-Identifier: MIT */
#include "rotation.h"
#include <stdio.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"check line %d\n",__LINE__);return 1;}}while(0)
static struct le2d_frame fixture(uint32_t direction)
{
    struct le2d_frame f={0};struct le2d_op *o=&f.ops[0];
    f.abi=LE2D_ABI;f.frame_id=1;f.scene_generation=1;f.op_count=1;
    f.target=(struct le2d_image){.format=LE2D_AR24,.width=10,.height=9,.plane_count=1,
        .planes={{.storage_id=2,.generation=1,.bytes=4096,.offset=80,.stride=64}}};
    o->kind=LE2D_ROTATE;o->rotation=direction;o->opacity=255;
    o->source=(struct le2d_image){.format=LE2D_AR24,.width=7,.height=5,.plane_count=1,
        .planes={{.storage_id=1,.generation=1,.bytes=4096,.offset=64,.stride=32}}};
    o->src=(struct le2d_rect){1,1,5,3};o->dst=(struct le2d_rect){3,2,3,5};
    o->clip=(struct le2d_rect){0,0,10,9};return f;
}
static void initial(uint8_t *s,uint8_t *d)
{
    uint32_t x,y;unsigned i;static const uint32_t anchors[4]={0xff0000ffu,0xff00ff00u,0xffff0000u,0xffffff00u};
    memset(s,0x6d,4096);memset(d,0xa5,4096);
    for(y=0;y<5;++y)for(x=0;x<7;++x){size_t n=64u+y*32u+x*4u;
        s[n]=(uint8_t)(x*29u+y*3u);s[n+1u]=(uint8_t)(y*41u+x*2u);s[n+2u]=(uint8_t)(x*13u+y*17u);s[n+3u]=255;}
    for(i=0;i<4;++i){size_t n=64u+(i/2u?3u:1u)*32u+(i%2u?5u:1u)*4u;uint32_t c=anchors[i];
        s[n]=(uint8_t)c;s[n+1u]=(uint8_t)(c>>8);s[n+2u]=(uint8_t)(c>>16);s[n+3u]=(uint8_t)(c>>24);}
}
/* Independent forward mapping: iterate the source crop, no planner/inverse. */
static void forward(const struct le2d_frame *f,const uint8_t *s,uint8_t *d)
{
    const struct le2d_op *o=&f->ops[0];uint32_t x,y;
    for(y=0;y<o->src.h;++y)for(x=0;x<o->src.w;++x){
        uint32_t dx,dy;size_t si,di;
        if(o->rotation==LR_CLOCKWISE){dx=o->src.h-1u-y;dy=x;}else{dx=y;dy=o->src.w-1u-x;}
        dx+=o->dst.x;dy+=o->dst.y;
        if(dx<o->clip.x || dx>=o->clip.x+o->clip.w || dy<o->clip.y || dy>=o->clip.y+o->clip.h)continue;
        si=(size_t)o->source.planes[0].offset+(size_t)(o->src.y+y)*o->source.planes[0].stride+(size_t)(o->src.x+x)*4u;
        di=(size_t)f->target.planes[0].offset+(size_t)dy*f->target.planes[0].stride+(size_t)dx*4u;
        memcpy(d+di,s+si,4);
    }
}
static int valid_cases(void)
{
    struct le2d_frame f;struct lr_plan plan;struct le2d_record record;
    uint8_t s[4096],saved[4096],actual[4096],expected[4096];
    uint32_t w,h,x,y,cw,ch,dir,clip;unsigned i;
    initial(s,actual);memcpy(saved,s,sizeof(s));
    for(w=1;w<=6;++w)for(h=1;h<=5;++h)for(y=0;y<h;++y)for(x=0;x<w;++x)
    for(cw=1;cw<=w-x;++cw)for(ch=1;ch<=h-y;++ch)for(dir=0;dir<2;++dir)for(clip=0;clip<3;++clip){
        f=fixture(dir?LR_COUNTERCLOCKWISE:LR_CLOCKWISE);
        f.ops[0].source.width=w;f.ops[0].source.height=h;
        f.ops[0].src=(struct le2d_rect){x,y,cw,ch};
        f.target.width=20;f.target.height=20;f.target.planes[0].stride=96;
        f.ops[0].dst=(struct le2d_rect){3,2,ch,cw};
        f.ops[0].clip=clip==0?(struct le2d_rect){0,0,20,20}:
                        clip==1?(struct le2d_rect){4,3,4,3}:(struct le2d_rect){15,15,1,1};
        memset(actual,0xa5,sizeof(actual));memcpy(expected,actual,sizeof(actual));forward(&f,s,expected);
        CHECK(lr_plan_frame(&f,&plan)==LE2D_OK);
        CHECK(plan.source_rotated_width==h && plan.source_rotated_height==w);
        CHECK(plan.rotated_crop_bounds.w==ch && plan.rotated_crop_bounds.h==cw);
        { uint32_t minx=UINT32_MAX,miny=UINT32_MAX,maxx=0,maxy=0,k;
          for(k=0;k<4;++k){uint32_t sx=x+(k%2u?cw-1u:0u),sy=y+(k/2u?ch-1u:0u),dx,dy;
            if(dir){dx=sy;dy=w-1u-sx;}else{dx=h-1u-sy;dy=sx;}
            if(dx<minx)minx=dx;
            if(dy<miny)miny=dy;
            if(dx>maxx)maxx=dx;
            if(dy>maxy)maxy=dy;
          }
          CHECK(plan.rotated_crop_bounds.x==minx && plan.rotated_crop_bounds.y==miny &&
                plan.rotated_crop_bounds.w==maxx-minx+1u && plan.rotated_crop_bounds.h==maxy-miny+1u);
        }
        CHECK(lr_reference(&f,s,sizeof(s),actual,sizeof(actual))==LE2D_OK);
        CHECK(!memcmp(actual,expected,sizeof(actual)) && !memcmp(s,saved,sizeof(s)));
        memset(&record,0xa5,sizeof(record));CHECK(lr_encode_disabled(&f,&record)==LE2D_UNSUPPORTED);
        CHECK(!record.word_count && !record.reloc_count && !record.abi && !record.frame_id);
        for(i=0;i<LE2D_MAX_WORDS;++i)if(record.words[i]){CHECK(0);}
    }
    f=fixture(LR_CLOCKWISE);CHECK(lr_plan_frame(&f,&plan)==LE2D_OK);
    CHECK(plan.rotated_crop_bounds.x==1 && plan.rotated_crop_bounds.y==1);
    f=fixture(LR_COUNTERCLOCKWISE);CHECK(lr_plan_frame(&f,&plan)==LE2D_OK);
    CHECK(plan.rotated_crop_bounds.x==1 && plan.rotated_crop_bounds.y==1);
    /* Portrait geometry planning only, no large CPU allocation or device. */
    f=fixture(LR_CLOCKWISE);f.ops[0].source.width=1080;f.ops[0].source.height=1920;
    f.ops[0].source.planes[0].stride=4352;f.ops[0].source.planes[0].bytes=16u*1024u*1024u;
    f.target.width=1920;f.target.height=1080;f.target.planes[0].stride=7680;f.target.planes[0].bytes=16u*1024u*1024u;
    f.ops[0].src=(struct le2d_rect){0,0,1080,1920};f.ops[0].dst=f.ops[0].clip=(struct le2d_rect){0,0,1920,1080};
    CHECK(lr_plan_frame(&f,&plan)==LE2D_OK && plan.writes.w==1920 && plan.writes.h==1080);
    return 0;
}
static int invalid_cases(void)
{
    struct le2d_frame f;struct lr_plan plan;struct le2d_record record;uint8_t s[4096],d[4096],copy[4096];unsigned i;
    initial(s,d);memcpy(copy,d,sizeof(d));
    for(i=0;i<37;++i){enum le2d_status status;f=fixture(LR_CLOCKWISE);
        switch(i){
        case 0:f.abi=0;break;case 1:f.frame_id=0;break;case 2:f.scene_generation=0;break;
        case 3:f.op_count=0;break;case 4:f.op_count=2;break;case 5:f.ops[0].kind=LE2D_COPY;break;
        case 6:f.ops[0].rotation=0;break;case 7:f.ops[0].rotation=180;break;case 8:f.ops[0].opacity=254;break;
        case 9:f.ops[0].color=LE2D_BT601_LIMITED;break;case 10:f.ops[0].argb=1;break;
        case 11:f.target.format=LE2D_XR24;break;case 12:f.ops[0].source.format=LE2D_NV12;break;
        case 13:f.target.modifier=1;break;case 14:f.ops[0].source.plane_count=2;break;
        case 15:f.target.width=0;break;case 16:f.ops[0].source.height=LE2D_MAX_DIM+1u;break;
        case 17:f.target.planes[0].storage_id=0;break;case 18:f.ops[0].source.planes[0].generation=0;break;
        case 19:f.target.planes[0].bytes=0;break;case 20:f.target.planes[0].bytes=UINT64_MAX;break;
        case 21:f.target.planes[0].offset=UINT64_MAX;break;case 22:f.target.planes[0].offset=4096;break;
        case 23:f.ops[0].source.planes[0].stride=1;break;case 24:f.target.planes[0].stride=32;break;
        case 25:f.ops[0].src.x=UINT32_MAX;break;case 26:f.ops[0].src.y=5;break;
        case 27:f.ops[0].src.w=UINT32_MAX;break;case 28:f.ops[0].src.h=0;break;
        case 29:f.ops[0].dst.x=8;break;case 30:f.ops[0].dst.h=4;break;
        case 31:f.ops[0].clip.x=UINT32_MAX;break;case 32:f.ops[0].clip.w=0;break;
        case 33:f.target.planes[0].storage_id=1;break;case 34:f.target.planes[0].offset=81;break;
        case 35:f.ops[0].source.planes[0].bytes=128;break;default:f.target.plane_count=0;break;}
        memset(&plan,0xa5,sizeof(plan));status=lr_plan_frame(&f,&plan);CHECK(status!=LE2D_OK);
        CHECK(!plan.source_rotated_width && !plan.writes.w && !plan.rotated_crop_bounds.w);
        CHECK(lr_reference(&f,s,sizeof(s),d,sizeof(d))==status && !memcmp(d,copy,sizeof(d)));
        memset(&record,0xa5,sizeof(record));CHECK(lr_encode_disabled(&f,&record)==status);
        CHECK(!record.word_count && !record.reloc_count && !record.words[0]);
    }
    f=fixture(LR_CLOCKWISE);
    CHECK(lr_plan_frame(NULL,&plan)==LE2D_INVALID && lr_plan_frame(&f,NULL)==LE2D_INVALID);
    CHECK(lr_reference(&f,NULL,sizeof(s),d,sizeof(d))==LE2D_INVALID);
    CHECK(lr_reference(&f,s,sizeof(s)-1u,d,sizeof(d))==LE2D_INVALID);
    CHECK(lr_reference(&f,s,sizeof(s),d,sizeof(d)-1u)==LE2D_INVALID);
    CHECK(lr_reference(&f,s,sizeof(s),s,sizeof(s))==LE2D_ALIAS);
    CHECK(lr_reference(&f,s,sizeof(s),s+4,sizeof(s))==LE2D_ALIAS);
    CHECK(lr_encode_disabled(NULL,&record)==LE2D_INVALID && lr_encode_disabled(&f,NULL)==LE2D_INVALID);
    CHECK(!memcmp(d,copy,sizeof(d)));return 0;
}
static void print_hex(const uint8_t *b)
{unsigned i;for(i=0;i<4096;++i)printf("%02x",(unsigned)b[i]);}
int main(void)
{
    uint8_t s[4096],d[4096];struct le2d_frame f;unsigned i;
    if(valid_cases() || invalid_cases())return 1;
    printf("{\"checks\":%u,\"device_execution\":false,\"packet_words\":0,\"source_hex\":\"",checks);
    initial(s,d);print_hex(s);printf("\",\"initial_hex\":\"");print_hex(d);
    for(i=0;i<4;++i){f=fixture(i%2u?LR_COUNTERCLOCKWISE:LR_CLOCKWISE);initial(s,d);
        if(i>=2)f.ops[0].clip=(struct le2d_rect){2,3,5,3};
        if(lr_reference(&f,s,sizeof(s),d,sizeof(d))!=LE2D_OK)return 1;
        printf("\",\"%s_hex\":\"",i==0?"cw":i==1?"ccw":i==2?"cw_clipped":"ccw_clipped");print_hex(d);}
    puts("\"}");return 0;
}
