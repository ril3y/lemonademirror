/* SPDX-License-Identifier: MIT */
#include "engine.h"
#include <errno.h>
#include <stdlib.h>
struct lumenos_gc520 *lumenos_gc520_new(const struct lumenos_gc520_producer *producer)
{
 struct lumenos_gc520 *c;
 struct lm_owner_ops owner[2];
 if(!producer || !producer->pull || !producer->release || !producer->finish)return NULL;
 c=malloc(sizeof(*c));
 if(!c)return NULL;
 owner[0]=*lm_linux_owner();
 owner[1]=owner[0];
 gp_init(c,ld_linux_ops(),owner,producer);
 return c;
}
int lumenos_gc520_setup(struct lumenos_gc520 *c){return gp_setup(c);
 }
int lumenos_gc520_prepare(struct lumenos_gc520 *c,uint32_t slot){return c?gp_prefetch(c,slot,c->next_index):-EINVAL;
 }
int lumenos_gc520_draw(struct lumenos_gc520 *c,uint32_t slot){return gp_draw(c,slot);
 }
int lumenos_gc520_consume(struct lumenos_gc520 *c,uint32_t slot,uint64_t *generation)
{int e;
 if(!generation)return -EINVAL;
 e=gp_commit(c,slot);
 if(!e)*generation=c->slots[slot].generation;
 return e;
 }
int lumenos_gc520_release(struct lumenos_gc520 *c,uint32_t slot,uint64_t generation){return gp_release(c,slot,generation);
 }
int lumenos_gc520_buffer(const struct lumenos_gc520 *c,uint32_t slot,struct lumenos_gc520_buffer *out)
{
 if(!c || !c->setup_complete || slot>=2u || !out)return -EINVAL;
 *out=(struct lumenos_gc520_buffer){c->slots[slot].owner.export_fd,1920,1080,7680,64,0x34325258u,0,LM_TARGET_BYTES};
 return 0;
}
int lumenos_gc520_uncertain(const struct lumenos_gc520 *c){return !c || c->quarantined;
 }
int lumenos_gc520_close(struct lumenos_gc520 *c){int e=gp_cleanup(c);
 if(!e)free(c);
 return e;
 }
