/* SPDX-License-Identifier: MIT */
#include "mock.h"
#include <stdio.h>
#include <string.h>

static unsigned checks;
#define CHECK(x) do {++checks;if(!(x)){fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x);return 1;}}while(0)
static struct le2d_image image(uint32_t w,uint32_t h,uint64_t id,uint32_t fmt)
{
    struct le2d_image im={0};uint32_t stride=((w+7u)/8u)*32u;
    im.format=fmt;im.width=w;im.height=h;im.plane_count=1;
    im.planes[0]=(struct le2d_plane){id,1,64+(uint64_t)stride*h+64,64,stride};
    return im;
}
static struct le2d_op op(uint32_t kind,struct le2d_image source,uint32_t w,uint32_t h)
{
    struct le2d_op o={0};o.kind=kind;o.source=source;o.opacity=255;
    o.src=(struct le2d_rect){0,0,source.width,source.height};
    o.dst=(struct le2d_rect){0,0,w,h};o.clip=o.dst;return o;
}
static struct le2d_ram ram(uint8_t *p,size_t n)
{struct le2d_ram r={{p,p},{n,n}};return r;}
static void put(const struct le2d_image *im,uint8_t *p,uint32_t x,uint32_t y,uint32_t v)
{
    size_t off=(size_t)im->planes[0].offset+(size_t)y*im->planes[0].stride+x*4u;
    p[off]=(uint8_t)v;p[off+1]=(uint8_t)(v>>8);p[off+2]=(uint8_t)(v>>16);p[off+3]=(uint8_t)(v>>24);
}
static uint32_t get(const struct le2d_image *im,const uint8_t *p,uint32_t x,uint32_t y)
{
    size_t off=(size_t)im->planes[0].offset+(size_t)y*im->planes[0].stride+x*4u;
    return (uint32_t)p[off]|((uint32_t)p[off+1]<<8)|((uint32_t)p[off+2]<<16)|((uint32_t)p[off+3]<<24);
}
static int packets(void)
{
    struct le2d_image dst=image(8,6,1,LE2D_AR24),src=image(8,6,2,LE2D_AR24);
    struct le2d_frame f={0};struct le2d_record record;struct le2d_decline why;
    uint8_t actual[1024],expected[1024],source[1024],before[1024];uint32_t x,y,i;
    struct mock_storage objects[]={{1,1,actual,sizeof(actual)},{2,1,source,sizeof(source)}};
    memset(actual,0xa5,sizeof(actual));memset(expected,0xa5,sizeof(expected));memset(source,0x5a,sizeof(source));
    for(y=0;y<6;++y)for(x=0;x<8;++x)put(&src,source,x,y,0xff000000u|(x<<16)|(y<<8)|(x+y));
    f.abi=LE2D_ABI;f.frame_id=17;f.scene_generation=3;f.target=dst;f.op_count=2;
    f.ops[0]=op(LE2D_CLEAR,src,8,6);f.ops[0].argb=0xff123456u;
    f.ops[1]=op(LE2D_COPY,src,4,3);f.ops[1].src=(struct le2d_rect){1,2,4,3};
    f.ops[1].dst=(struct le2d_rect){2,1,4,3};f.ops[1].clip=(struct le2d_rect){3,2,2,2};
    CHECK(le2d_encode(&f,&record,&why)==LE2D_OK);
    CHECK(record.frame_id==17 && record.scene_generation==3 && record.reloc_count==3);
    CHECK(record.words[0]==0x08010482u && record.words[1]==0);
    for(i=0;i<record.reloc_count;++i)CHECK(record.words[record.relocs[i].word_index]==0);
    CHECK(mock_execute(&record,objects,2)==0);
    CHECK(le2d_reference(&dst,ram(expected,sizeof(expected)),&f.ops[0],ram(source,sizeof(source)))==LE2D_OK);
    CHECK(le2d_reference(&dst,ram(expected,sizeof(expected)),&f.ops[1],ram(source,sizeof(source)))==LE2D_OK);
    CHECK(!memcmp(actual,expected,sizeof(actual)));
    CHECK(actual[0]==0xa5 && actual[1023]==0xa5);
    CHECK(get(&dst,actual,3,2)==get(&src,source,2,3));
    memcpy(before,actual,sizeof(actual));record.relocs[0].access=LE2D_READ;
    CHECK(mock_execute(&record,objects,2)!=0 && !memcmp(before,actual,sizeof(actual)));
    CHECK(le2d_encode(&f,&record,&why)==LE2D_OK);
    record.words[record.relocs[0].word_index]=0xdeadbeefu;
    CHECK(mock_execute(&record,objects,2)!=0);
    f.ops[1].kind=LE2D_OVER;f.ops[1].opacity=128;memset(&record,0xa5,sizeof(record));
    CHECK(le2d_encode(&f,&record,&why)==LE2D_UNSUPPORTED && why.op_index==1);
    CHECK(record.word_count==0 && record.reloc_count==0 && record.words[0]==0);
    f.ops[1].kind=LE2D_COPY;f.ops[1].opacity=255;f.ops[1].source.planes[0].storage_id=1;
    CHECK(le2d_encode(&f,&record,&why)==LE2D_ALIAS && !record.word_count);
    f.ops[1].source=src;f.ops[1].dst.x=UINT32_MAX;
    CHECK(le2d_encode(&f,&record,&why)==LE2D_INVALID && !record.word_count);
    f.ops[1].dst.x=2;f.target.planes[0].offset=UINT64_MAX;
    CHECK(le2d_encode(&f,&record,&why)==LE2D_INVALID);
    f.target=dst;f.target.planes[0].stride=33;
    CHECK(le2d_encode(&f,&record,&why)==LE2D_UNSUPPORTED);
    f.target=dst;f.op_count=LE2D_MAX_OPS+1;
    CHECK(le2d_encode(&f,&record,&why)==LE2D_INVALID);
    return 0;
}
static int rotations(void)
{
    struct le2d_image src=image(2,3,2,LE2D_AR24),dst=image(3,2,1,LE2D_AR24);
    uint8_t source[512]={0},target[512]={0};uint32_t i,k;
    const uint32_t angles[]={90,180,270};
    const uint32_t expected[][6]={{5,3,1,6,4,2},{6,5,4,3,2,1},{2,4,6,1,3,5}};
    for(i=0;i<6;++i)put(&src,source,i%2,i/2,0xff000000u|(i+1u));
    for(k=0;k<3;++k){
        struct le2d_op o;
        dst=image(angles[k]==180?2:3,angles[k]==180?3:2,1,LE2D_AR24);
        o=op(LE2D_ROTATE,src,dst.width,dst.height);o.rotation=angles[k];
        CHECK(le2d_reference(&dst,ram(target,sizeof(target)),&o,ram(source,sizeof(source)))==LE2D_OK);
        for(i=0;i<6;++i)CHECK((get(&dst,target,i%dst.width,i/dst.width)&255u)==expected[k][i]);
    }
    return 0;
}
static int alpha_scale(void)
{
    struct le2d_image src=image(2,2,2,LE2D_AR24),dst=image(4,4,1,LE2D_AR24);
    uint8_t source[512]={0},target[512]={0},before[512];uint32_t x,y;
    struct le2d_op o=op(LE2D_SCALE,src,4,4);
    put(&src,source,0,0,0xff000001u);put(&src,source,1,0,0xff000002u);
    put(&src,source,0,1,0xff000003u);put(&src,source,1,1,0xff000004u);
    CHECK(le2d_reference(&dst,ram(target,sizeof(target)),&o,ram(source,sizeof(source)))==LE2D_OK);
    for(y=0;y<4;++y)for(x=0;x<4;++x)CHECK((get(&dst,target,x,y)&255u)==1+x/2+(y/2)*2);
    dst=image(2,2,1,LE2D_AR24);o=op(LE2D_OVER,src,2,2);
    for(y=0;y<2;++y)for(x=0;x<2;++x){put(&src,source,x,y,0x80800000u);put(&dst,target,x,y,0xff0000ffu);}
    CHECK(le2d_reference(&dst,ram(target,sizeof(target)),&o,ram(source,sizeof(source)))==LE2D_OK);
    CHECK(get(&dst,target,0,0)==0xff80007fu);
    put(&dst,target,0,0,0xff0000ffu);o.opacity=128;
    CHECK(le2d_reference(&dst,ram(target,sizeof(target)),&o,ram(source,sizeof(source)))==LE2D_OK);
    CHECK(get(&dst,target,0,0)==0xff4000bfu);
    memcpy(before,target,sizeof(target));put(&src,source,1,1,0x100000ffu);
    CHECK(le2d_reference(&dst,ram(target,sizeof(target)),&o,ram(source,sizeof(source)))==LE2D_INVALID);
    CHECK(!memcmp(before,target,sizeof(target)));
    CHECK(le2d_reference(&dst,ram(target,sizeof(target)),&o,ram(target,sizeof(target)))==LE2D_ALIAS);
    return 0;
}
static int colors(void)
{
    struct le2d_image src={0},dst=image(2,2,1,LE2D_AR24);
    uint8_t source[256]={0},target[256]={0};struct le2d_op o;
    src.format=LE2D_NV12;src.width=2;src.height=2;src.plane_count=2;
    src.planes[0]=(struct le2d_plane){2,1,256,64,8};src.planes[1]=(struct le2d_plane){2,1,256,96,8};
    source[64]=16;source[65]=235;source[72]=81;source[73]=81;source[96]=128;source[97]=128;
    o=op(LE2D_CSC,src,2,2);o.color=LE2D_BT601_LIMITED;
    CHECK(le2d_reference(&dst,ram(target,sizeof(target)),&o,ram(source,sizeof(source)))==LE2D_OK);
    CHECK(get(&dst,target,0,0)==0xff000000u && get(&dst,target,1,0)==0xffffffffu);
    source[96]=90;source[97]=240;
    CHECK(le2d_reference(&dst,ram(target,sizeof(target)),&o,ram(source,sizeof(source)))==LE2D_OK);
    CHECK(get(&dst,target,0,1)==0xffff0000u);
    o.color=LE2D_BT709_LIMITED;
    CHECK(le2d_reference(&dst,ram(target,sizeof(target)),&o,ram(source,sizeof(source)))==LE2D_OK);
    CHECK(get(&dst,target,0,1)==0xffff1800u);
    o.source.planes[1].offset=64;
    CHECK(le2d_reference(&dst,ram(target,sizeof(target)),&o,ram(source,sizeof(source)))==LE2D_INVALID);
    o.source=src;o.src.x=1;o.src.w=1;
    CHECK(le2d_reference(&dst,ram(target,sizeof(target)),&o,ram(source,sizeof(source)))==LE2D_UNSUPPORTED);
    o=op(LE2D_CSC,src,2,2);o.color=999;
    CHECK(le2d_reference(&dst,ram(target,sizeof(target)),&o,ram(source,sizeof(source)))==LE2D_UNSUPPORTED);
    return 0;
}
static int combinations(void)
{
    struct le2d_image src={0},a=image(2,2,3,LE2D_AR24),b=image(2,2,4,LE2D_AR24);
    struct le2d_image c=image(4,4,5,LE2D_AR24),widget=image(4,4,6,LE2D_AR24);
    uint8_t yuv[256]={0},abuf[256]={0},bbuf[256]={0},cbuf[512]={0},wbuf[512]={0};
    uint32_t x,y;struct le2d_op o;
    src.format=LE2D_NV12;src.width=2;src.height=2;src.plane_count=2;
    src.planes[0]=(struct le2d_plane){2,1,256,64,8};src.planes[1]=(struct le2d_plane){2,1,256,96,8};
    yuv[64]=16;yuv[65]=235;yuv[72]=235;yuv[73]=16;yuv[96]=128;yuv[97]=128;
    o=op(LE2D_CSC,src,2,2);o.color=LE2D_BT601_LIMITED;
    CHECK(le2d_reference(&a,ram(abuf,sizeof(abuf)),&o,ram(yuv,sizeof(yuv)))==LE2D_OK);
    o=op(LE2D_ROTATE,a,2,2);o.rotation=90;
    CHECK(le2d_reference(&b,ram(bbuf,sizeof(bbuf)),&o,ram(abuf,sizeof(abuf)))==LE2D_OK);
    o=op(LE2D_SCALE,b,4,4);
    CHECK(le2d_reference(&c,ram(cbuf,sizeof(cbuf)),&o,ram(bbuf,sizeof(bbuf)))==LE2D_OK);
    for(y=0;y<4;++y)for(x=0;x<4;++x)put(&widget,wbuf,x,y,0x80800000u);
    o=op(LE2D_OVER,widget,4,4);
    CHECK(le2d_reference(&c,ram(cbuf,sizeof(cbuf)),&o,ram(wbuf,sizeof(wbuf)))==LE2D_OK);
    CHECK(get(&c,cbuf,0,0)==0xffff7f7fu && get(&c,cbuf,3,0)==0xff800000u);
    CHECK(get(&c,cbuf,0,3)==0xff800000u && get(&c,cbuf,3,3)==0xffff7f7fu);
    return 0;
}
static int boundaries(void)
{
    struct le2d_frame f={0};struct le2d_record a,b;struct le2d_decline why;
    uint32_t i;const uint32_t deferred[]={LE2D_ROTATE,LE2D_CSC,LE2D_SCALE};
    f.abi=LE2D_ABI;f.frame_id=1;f.scene_generation=1;f.target=image(8,8,1,LE2D_AR24);
    f.op_count=LE2D_MAX_OPS;
    for(i=0;i<f.op_count;++i)f.ops[i]=op(LE2D_CLEAR,image(8,8,2,LE2D_AR24),8,8);
    CHECK(le2d_encode(&f,&a,&why)==LE2D_OK);
    CHECK(a.word_count<=LE2D_MAX_WORDS && a.reloc_count==LE2D_MAX_OPS);
    CHECK(le2d_encode(&f,&b,&why)==LE2D_OK && !memcmp(&a,&b,sizeof(a)));
    f.op_count=1;
    for(i=0;i<3;++i){
        f.ops[0].kind=deferred[i];
        CHECK(le2d_encode(&f,&a,&why)==LE2D_UNSUPPORTED);
        CHECK(a.word_count==0 && a.reloc_count==0);
    }
    f.ops[0].kind=LE2D_CLEAR;f.ops[0].clip.x=UINT32_MAX;
    CHECK(le2d_encode(&f,&a,&why)==LE2D_INVALID && !a.word_count);
    return 0;
}
static int mutate_register(struct le2d_record *r,uint32_t reg,uint32_t value)
{
    uint32_t i;
    for(i=0;i+1<r->word_count;++i)if(r->words[i]==(0x08010000u|(reg>>2))){
        r->words[i+1]=value;return 1;
    }
    return 0;
}
static int strict_record_contract(void)
{
    struct le2d_image dst=image(8,6,1,LE2D_AR24),src=image(8,6,2,LE2D_AR24);
    struct le2d_frame f={0};struct le2d_record good,bad;struct le2d_decline why;
    uint8_t target[1024],source[1024],before[1024];size_t i;
    struct mock_storage objects[]={{1,1,target,sizeof(target)},{2,1,source,sizeof(source)}};
    struct mock_storage duplicates[3];
    const uint32_t changes[][2]={{0x120c,0x06000040u}, /* relative instead of absolute */
        {0x120c,0x05000000u},{0x1234,0x2106u},{0x126c,1},{0x125c,0x00303333u},
        {0x1280,1},{0x1230,0x10000u},{0x122c,0},{0x1204,0}};
    memset(target,0xa5,sizeof(target));memset(source,0x5a,sizeof(source));memcpy(before,target,sizeof(target));
    f.abi=LE2D_ABI;f.frame_id=1;f.scene_generation=1;f.target=dst;f.op_count=1;
    f.ops[0]=op(LE2D_COPY,src,4,3);f.ops[0].src=(struct le2d_rect){0,0,4,3};
    f.ops[0].dst=(struct le2d_rect){1,1,4,3};f.ops[0].clip=(struct le2d_rect){0,0,8,6};
    CHECK(le2d_encode(&f,&good,&why)==LE2D_OK);
    for(i=0;i<sizeof(changes)/sizeof(changes[0]);++i){
        bad=good;CHECK(mutate_register(&bad,changes[i][0],changes[i][1]));
        CHECK(mock_execute(&bad,objects,2)!=0);
        CHECK(!memcmp(before,target,sizeof(target)));
    }
    bad=good;bad.word_count-=2;
    CHECK(mock_execute(&bad,objects,2)!=0 && !memcmp(before,target,sizeof(target)));
    bad=good;bad.words[bad.word_count-1]=0;
    CHECK(mock_execute(&bad,objects,2)!=0);
    bad=good;bad.relocs[1].access=LE2D_WRITE;
    CHECK(mock_execute(&bad,objects,2)!=0);
    bad=good;bad.relocs[0].generation++;
    CHECK(mock_execute(&bad,objects,2)!=0);
    memcpy(duplicates,objects,sizeof(objects));duplicates[2]=objects[0];
    CHECK(mock_execute(&good,duplicates,3)!=0);
    objects[1].data=target;
    CHECK(mock_execute(&good,objects,2)!=0);
    objects[1].data=source;
    f.op_count=2;f.ops[1]=f.ops[0];
    CHECK(le2d_encode(&f,&bad,&why)==LE2D_OK);
    f.ops[1].source.planes[0].bytes++;
    CHECK(le2d_encode(&f,&bad,&why)==LE2D_INVALID && why.op_index==1);
    CHECK(bad.word_count==0 && bad.reloc_count==0);
    return 0;
}
static int last_register(struct le2d_record *r,uint32_t reg,uint32_t *value,int replace)
{
    uint32_t i,last=UINT32_MAX;
    for(i=0;i+1<r->word_count;++i)
        if(r->words[i]==(0x08010000u|(reg>>2)))last=i+1;
    if(last==UINT32_MAX)return 0;
    if(replace)r->words[last]=*value;else *value=r->words[last];
    return 1;
}
static int alpha_packets(void)
{
    struct le2d_image dst=image(8,6,1,LE2D_AR24),src=image(8,6,2,LE2D_AR24);
    struct le2d_frame f={0};struct le2d_record record,bad;struct le2d_decline why;
    uint8_t actual[1024],expected[1024],source[1024],before[1024];
    const uint32_t alphas[]={0,1,2,127,128,254,255},dest_alphas[]={0,1,127,254,255};
    const uint32_t state_golden[][2]={{0x127c,1},{0x1280,0x31000000u},
        {0x12d0,0},{0x12c8,0},{0x12cc,0},{0x120c,0x06000000u},{0x1234,0x2006u}};
    const uint32_t mutations[][2]={{0x127c,2},{0x1280,0x32110000u},{0x12d0,0x11},
        {0x12c8,0x80000000u},{0x12cc,0xff000000u},{0x120c,0x06000040u},
        {0x1234,0x2005u},{0x1280,0x31000200u},{0x127c,0}};
    struct mock_storage objects[]={{1,1,actual,sizeof(actual)},{2,1,source,sizeof(source)}};
    size_t i,j;uint32_t x,y,v;
    f.abi=LE2D_ABI;f.frame_id=73;f.scene_generation=9;f.target=dst;f.op_count=1;
    f.ops[0]=op(LE2D_OVER,src,4,3);f.ops[0].src=(struct le2d_rect){1,2,4,3};
    f.ops[0].dst=(struct le2d_rect){2,1,4,3};f.ops[0].clip=(struct le2d_rect){3,2,2,2};
    for(i=0;i<sizeof(alphas)/sizeof(alphas[0]);++i)
        for(j=0;j<sizeof(dest_alphas)/sizeof(dest_alphas[0]);++j){
            uint32_t a=alphas[i],d=dest_alphas[j];
            memset(actual,0xa5,sizeof(actual));memset(expected,0xa5,sizeof(expected));memset(source,0x5a,sizeof(source));
            for(y=0;y<6;++y)for(x=0;x<8;++x){
                put(&src,source,x,y,(a<<24)|((a*x/7u)<<16)|((a*y/5u)<<8)|(a/3u));
                put(&dst,actual,x,y,(d<<24)|((d/4u)<<16)|((d/2u)<<8)|d);
            }
            memcpy(expected,actual,sizeof(actual));
            CHECK(le2d_encode(&f,&record,&why)==LE2D_OK);
            CHECK(mock_execute(&record,objects,2)==0);
            CHECK(le2d_reference(&dst,ram(expected,sizeof(expected)),&f.ops[0],ram(source,sizeof(source)))==LE2D_OK);
            CHECK(!memcmp(actual,expected,sizeof(actual)));
        }
    CHECK(record.reloc_count==2 && record.relocs[0].access==LE2D_READ && record.relocs[1].access==3);
    for(i=0;i<sizeof(state_golden)/sizeof(state_golden[0]);++i){
        v=0;CHECK(last_register(&record,state_golden[i][0],&v,0));CHECK(v==state_golden[i][1]);
    }
    memcpy(before,actual,sizeof(actual));
    for(i=0;i<sizeof(mutations)/sizeof(mutations[0]);++i){
        bad=record;v=mutations[i][1];CHECK(last_register(&bad,mutations[i][0],&v,1));
        CHECK(mock_execute(&bad,objects,2)!=0 && !memcmp(before,actual,sizeof(actual)));
    }
    f.ops[0].opacity=128;CHECK(le2d_encode(&f,&bad,&why)==LE2D_UNSUPPORTED && !bad.word_count);
    f.ops[0].opacity=0;CHECK(le2d_encode(&f,&bad,&why)==LE2D_UNSUPPORTED && !bad.word_count);
    f.ops[0].opacity=255;f.target.format=LE2D_XR24;
    CHECK(le2d_encode(&f,&bad,&why)==LE2D_UNSUPPORTED && !bad.word_count);
    f.target=dst;f.ops[0].source.format=LE2D_XR24;
    CHECK(le2d_encode(&f,&bad,&why)==LE2D_UNSUPPORTED && !bad.word_count);
    f.ops[0].source=src;f.ops[0].rotation=90;
    CHECK(le2d_encode(&f,&bad,&why)==LE2D_UNSUPPORTED && !bad.word_count);
    f.ops[0].rotation=0;
    f.ops[1]=f.ops[0];f.ops[1].opacity=128;f.ops[0]=op(LE2D_CLEAR,src,8,6);f.op_count=2;
    CHECK(le2d_encode(&f,&bad,&why)==LE2D_UNSUPPORTED && why.op_index==1 && !bad.word_count);
    /* Clear -> OVER -> copy -> clear must restore non-blending state each time. */
    f.ops[0].argb=0xff0000ffu;f.ops[1].opacity=255;
    f.ops[2]=op(LE2D_COPY,src,2,2);f.ops[2].src=(struct le2d_rect){0,0,2,2};
    f.ops[3]=op(LE2D_CLEAR,src,1,1);f.ops[3].dst=(struct le2d_rect){7,5,1,1};
    f.ops[3].clip=(struct le2d_rect){0,0,8,6};f.ops[3].argb=0xffabcdefu;f.op_count=4;
    memset(actual,0xa5,sizeof(actual));memcpy(expected,actual,sizeof(actual));
    CHECK(le2d_encode(&f,&record,&why)==LE2D_OK && mock_execute(&record,objects,2)==0);
    for(i=0;i<4;++i)CHECK(le2d_reference(&dst,ram(expected,sizeof(expected)),&f.ops[i],ram(source,sizeof(source)))==LE2D_OK);
    CHECK(!memcmp(actual,expected,sizeof(actual)) && get(&dst,actual,7,5)==0xffabcdefu);
    f.op_count=LE2D_MAX_OPS;
    for(i=0;i<LE2D_MAX_OPS;++i)f.ops[i]=op(LE2D_OVER,src,8,6);
    CHECK(le2d_encode(&f,&record,&why)==LE2D_OK && record.reloc_count==LE2D_MAX_RELOCS && record.word_count<=LE2D_MAX_WORDS);
    for(y=0;y<6;++y)for(x=0;x<8;++x){
        put(&src,source,x,y,0x40302010u);put(&dst,actual,x,y,0x80402010u);
    }
    memcpy(expected,actual,sizeof(actual));
    CHECK(mock_execute(&record,objects,2)==0);
    for(i=0;i<LE2D_MAX_OPS;++i)
        CHECK(le2d_reference(&dst,ram(expected,sizeof(expected)),&f.ops[i],ram(source,sizeof(source)))==LE2D_OK);
    CHECK(!memcmp(actual,expected,sizeof(actual)));
    return 0;
}
int host_suite(void)
{
    checks=0;
    if(packets()||rotations()||alpha_scale()||colors()||combinations()||boundaries()||strict_record_contract()||alpha_packets())return 1;
    printf("{\"host_checks\":%u,\"result\":\"pass\",\"device_transport\":false,\"gpu_qualified\":false}\n",checks);
    return 0;
}
