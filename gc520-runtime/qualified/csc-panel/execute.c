/* SPDX-License-Identifier: MIT */
#include "panel.h"
#include <errno.h>
#include <string.h>
static int request(struct lp_context *c,unsigned long op,void *arg)
{return c->ops.request(c->ops.user,c->fd,op,arg);}
void lp_init(struct lp_context *c,const struct lt_ops *ops)
{
    if(!c)return;
    memset(c,0,sizeof(*c));if(ops)c->ops=*ops;c->fd=-1;c->fence_fd=-1;
}
int lp_cleanup(struct lp_context *c)
{
    unsigned i;int e,error=0;
    if(!c)return -EINVAL;
    if(c->state==LT_QUARANTINED || c->state==LT_ATTEMPTED || c->state==LT_INFLIGHT)return -EBUSY;
    if(c->cleanup_called)return -EALREADY;
    c->cleanup_called=1;
    if(c->fence_fd>=0){int fd=c->fence_fd;c->fence_fd=-1;e=c->ops.close_fd(c->ops.user,fd);if(e)error=e;}
    for(i=2;i>0;--i){struct lt_bo *bo=&c->bo[i-1u];
        if(bo->map){e=c->ops.unmap(c->ops.user,bo->map,LP_BO_BYTES);if(e && !error)error=e;if(!e)bo->map=NULL;}
        if(bo->handle && c->fd>=0){struct drm_gem_close a={bo->handle,0};bo->handle=0;
            e=request(c,DRM_IOCTL_GEM_CLOSE,&a);if(e && !error)error=e;}
    }
    if(c->fd>=0){int fd=c->fd;c->fd=-1;e=c->ops.close_fd(c->ops.user,fd);if(e && !error)error=e;}
    return error;
}
