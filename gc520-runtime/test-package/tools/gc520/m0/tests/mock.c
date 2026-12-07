/* SPDX-License-Identifier: MIT */
/* Independent small packet decoder. RAM only; no DRM, EGL, libdrm or syscall. */
#include "mock.h"
#include <string.h>

struct address {struct mock_storage *storage;uint64_t offset;};
static int overlaps(const struct mock_storage *a,const struct mock_storage *b)
{
    uintptr_t x=(uintptr_t)a->data,y=(uintptr_t)b->data;
    return x<=y ? y-x<a->size : x-y<b->size;
}
static uint32_t premultiplied_over(uint32_t source,uint32_t destination)
{
    uint32_t out=0,k,inv=255u-(source>>24);
    /* Independent rounded /255 identity, distinct from reference.c division. */
    for(k=0;k<4;++k){
        uint32_t product=((destination>>(8*k))&255u)*inv+128u;
        uint32_t value=((source>>(8*k))&255u)+((product+(product>>8))>>8);
        if(value>255u)value=255u;
        out|=value<<(8*k);
    }
    return out;
}
static int allowed(uint32_t reg)
{
    static const uint32_t regs[]={0x1200,0x1204,0x1208,0x120c,0x1210,0x1214,0x1218,
        0x121c,0x1220,0x1224,0x1228,0x122c,0x1230,0x1234,0x125c,0x1260,0x1264,
        0x1268,0x126c,0x1270,0x1274,0x1278,0x127c,0x1280,0x12b4,0x12b8,0x12bc,
        0x12c0,0x12c4,0x12c8,0x12cc,0x12d0,0x12d4,0x12d8,0x12e8,0x12ec,0x380c};
    size_t i;for(i=0;i<sizeof(regs)/sizeof(regs[0]);++i)if(regs[i]==reg)return 1;
    return 0;
}
static int resolve(const struct le2d_record *r,uint32_t word,uint32_t need,
                   struct mock_storage *s,size_t n,struct address *out)
{
    size_t i,j;unsigned matches=0;
    for(i=0;i<r->reloc_count;++i)if(r->relocs[i].word_index==word){
        const struct le2d_reloc *p=&r->relocs[i];
        ++matches;
        if((p->access&need)!=need || p->access>3 || r->words[word]!=0)return -1;
        for(j=0;j<n;++j)if(s[j].id==p->storage_id && s[j].generation==p->generation)break;
        if(j==n || !s[j].data || s[j].size>LE2D_MAX_STORAGE ||
            p->offset>=s[j].size || p->offset%64)return -1;
        out->storage=&s[j];out->offset=p->offset;
    }
    return matches==1 ? 0:-1;
}
static int run(const struct le2d_record *r,struct mock_storage *s,size_t n,int write)
{
    uint32_t state[0x4000/4]={0},pos=0,seen_relocs=0;
    struct address src={0},dst={0};
    while(pos<r->word_count){
        uint32_t h=r->words[pos];
        if((h>>27)==1){
            uint32_t reg=(h&0xffffu)*4u,value;
            if((h&0x07ff0000u)!=0x00010000u || pos+2>r->word_count || !allowed(reg))return -1;
            value=r->words[pos+1];
            if(reg==0x1200 || reg==0x1228){
                if(resolve(r,pos+1,reg==0x1200?LE2D_READ:(LE2D_READ|LE2D_WRITE),s,n,reg==0x1200?&src:&dst))return -1;
                ++seen_relocs;
            }
            state[reg/4]=value;pos+=2;
        }else if(h==0x20000100u){
            uint32_t start,end,x0,y0,x1,y1,x,y,command,format,alpha;
            if(pos+4>r->word_count || r->words[pos+1] || !dst.storage)return -1;
            start=r->words[pos+2];end=r->words[pos+3];
            x0=start&65535u;y0=start>>16;x1=end&65535u;y1=end>>16;
            command=(state[0x1234/4]>>12)&15u;format=state[0x1234/4]&31u;
            alpha=state[0x127c/4];
            if(alpha>1 || (alpha && (command!=2 || format!=6 || state[0x1280/4]!=0x31000000u)) ||
                (!alpha && state[0x1280/4]))return -1;
            if((command!=0 && command!=2) || (format!=5 && format!=6) || x1<=x0 || y1<=y0 ||
                x1>LE2D_MAX_DIM || y1>LE2D_MAX_DIM ||
                state[0x12bc/4] || state[0x12d8/4] || state[0x12c8/4] || state[0x12cc/4] ||
                state[0x1208/4] || state[0x1230/4] || state[0x12b4/4] || state[0x12b8/4] ||
                state[0x12d0/4] || state[0x12d4/4] || state[0x126c/4] ||
                state[0x125c/4]!=0x0030ccccu ||
                state[0x1234/4]!=(format|(command<<12)) ||
                !state[0x122c/4] || state[0x122c/4]%32 || state[0x122c/4]>0x3ffffu ||
                (uint64_t)x1*4u>state[0x122c/4])return -1;
            if(dst.offset+(uint64_t)(y1-1)*state[0x122c/4]+(uint64_t)x1*4u>dst.storage->size)return -1;
            if(command==2){
                uint32_t ox=state[0x1210/4]&65535u,oy=state[0x1210/4]>>16;
                if(!src.storage || overlaps(src.storage,dst.storage) ||
                    state[0x120c/4]!=(format<<24) || !state[0x1204/4] ||
                    state[0x1204/4]%32 || state[0x1204/4]>0x3ffffu ||
                    ox+(x1-x0)>LE2D_MAX_DIM || oy+(y1-y0)>LE2D_MAX_DIM ||
                    (uint64_t)(ox+x1-x0)*4u>state[0x1204/4] ||
                    src.offset+(uint64_t)(oy+y1-y0-1)*state[0x1204/4]+(uint64_t)(ox+x1-x0)*4u>src.storage->size)return -1;
            }
            for(y=y0;y<y1;++y)for(x=x0;x<x1;++x){
                uint32_t tl=state[0x1260/4],br=state[0x1264/4],color=state[0x12c0/4];
                uint64_t off;
                uint8_t *p;
                if(x<(tl&65535u)||y<(tl>>16)||x>=(br&65535u)||y>=(br>>16))continue;
                off=dst.offset+(uint64_t)y*state[0x122c/4]+(uint64_t)x*4u;
                if(off>dst.storage->size || dst.storage->size-off<4)return -1;
                p=dst.storage->data+(size_t)off;
                if(command==2){
                    uint32_t origin=state[0x1210/4];
                    uint64_t so=src.offset+((uint64_t)(origin>>16)+y-y0)*state[0x1204/4]+
                        ((uint64_t)(origin&65535u)+x-x0)*4u;
                    const uint8_t *q;
                    if(so>src.storage->size || src.storage->size-so<4)return -1;
                    q=src.storage->data+(size_t)so;
                    color=(uint32_t)q[0]|((uint32_t)q[1]<<8)|((uint32_t)q[2]<<16)|((uint32_t)q[3]<<24);
                }
                if(write && alpha){
                    uint32_t previous=(uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
                    color=premultiplied_over(color,previous);
                }
                if(format==5)color|=0xff000000u;
                if(write){p[0]=(uint8_t)color;p[1]=(uint8_t)(color>>8);p[2]=(uint8_t)(color>>16);p[3]=(uint8_t)(color>>24);}
            }
            pos+=4;
        }else return -1;
    }
    return seen_relocs==r->reloc_count ? 0:-1;
}
int mock_execute(const struct le2d_record *r,struct mock_storage *s,size_t n)
{
    uint32_t i,j;
    if(!r || !s || n>LE2D_MAX_RELOCS || r->abi!=LE2D_ABI || r->word_count>LE2D_MAX_WORDS ||
       r->reloc_count>LE2D_MAX_RELOCS)return -1;
    if(r->word_count<2 || r->words[r->word_count-2]!=0x08010e03u ||
        r->words[r->word_count-1]!=8u)return -1;
    for(i=0;i<n;++i)for(j=0;j<i;++j)
        if(s[i].id==s[j].id && s[i].generation==s[j].generation)return -1;
    for(i=0;i<r->reloc_count;++i){
        if(r->relocs[i].word_index>=r->word_count)return -1;
        for(j=0;j<i;++j)if(r->relocs[i].word_index==r->relocs[j].word_index)return -1;
    }
    if(run(r,s,n,0))return -1;
    return run(r,s,n,1);
}
