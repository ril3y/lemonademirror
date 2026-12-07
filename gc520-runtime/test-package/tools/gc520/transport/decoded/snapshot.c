/* SPDX-License-Identifier: MIT */
#include "decoded.h"
#include "linux/dma-buf.h"
#include <errno.h>
#include <string.h>
int ld_snapshot(const struct ld_source *s,const uint8_t *mapping,size_t mapped,
                uint8_t *out,size_t bytes,const struct ld_read_ops *ops,struct ld_read_result *r)
{
    int e;uintptr_t a=(uintptr_t)mapping,b=(uintptr_t)out;
    if(!r)return -EINVAL;
    memset(r,0,sizeof(*r));
    if(ld_validate(s) || !mapping || !out || mapped!=s->fd_bytes ||
       bytes!=LD_PACKED_BYTES || !ops || !ops->sync){r->error=-EINVAL;return -EINVAL;}
    if(a>UINTPTR_MAX-mapped || b>UINTPTR_MAX-bytes ||
       (a<b+bytes && b<a+mapped)){r->error=-EINVAL;return -EINVAL;}
    e=ops->sync(ops->user,s->fd,DMA_BUF_SYNC_START|DMA_BUF_SYNC_READ);
    if(e){r->error=e;return e;}
    ++r->starts;
    for(unsigned y=0;y<1920u;++y)memcpy(out+y*1080u,mapping+s->offset[0]+(size_t)y*1088u,1080);
    for(unsigned y=0;y<960u;++y)memcpy(out+2073600u+y*1080u,mapping+s->offset[1]+(size_t)y*1088u,1080);
    ++r->ends;e=ops->sync(ops->user,s->fd,DMA_BUF_SYNC_END|DMA_BUF_SYNC_READ);
    r->error=e;return e;
}
