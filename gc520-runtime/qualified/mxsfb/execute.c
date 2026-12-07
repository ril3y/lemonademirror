/* SPDX-License-Identifier: MIT */
#include "mxsfb.h"
#include <errno.h>
#include <string.h>
void lm_init(struct lm_context *c,const struct lt_ops *gpu,const struct lm_owner_ops *owner)
{memset(c,0,sizeof(*c));lp_init(&c->gpu,gpu);c->owner=*owner;c->owner_fd=-1;c->export_fd=-1;}
int lm_cleanup(struct lm_context *c)
{
 int e,error;struct lp_context *g=&c->gpu;
 if(g->state==LT_QUARANTINED || g->state==LT_ATTEMPTED || g->state==LT_INFLIGHT)return -EBUSY;
 error=lp_cleanup(g);
 if(c->owner_map){void *map=c->owner_map;c->owner_map=NULL;
  e=c->owner.unmap(c->owner.user,map,LM_TARGET_BYTES);if(e && !error)error=e;}
 if(c->export_fd>=0){int fd=c->export_fd;c->export_fd=-1;e=c->owner.close(c->owner.user,fd);if(e && !error)error=e;}
 if(c->owner_handle && c->owner_fd>=0){struct drm_mode_destroy_dumb a={c->owner_handle};c->owner_handle=0;
  e=c->owner.request(c->owner.user,c->owner_fd,DRM_IOCTL_MODE_DESTROY_DUMB,&a);if(e && !error)error=e;}
 if(c->owner_fd>=0){int fd=c->owner_fd;c->owner_fd=-1;e=c->owner.close(c->owner.user,fd);if(e && !error)error=e;}
 return error;
}
