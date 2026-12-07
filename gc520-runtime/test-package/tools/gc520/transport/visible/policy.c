/* SPDX-License-Identifier: MIT */
#include "visible.h"
#include <errno.h>
#include <string.h>
int lv_preflight(const struct lv_gates *g)
{
 if(!g || g->globals!=31u || g->outputs!=1u || g->width!=1920u || g->height!=1080u || g->refresh!=60000u ||
    g->scale!=1u || g->transform!=1u || g->configured!=1u || g->fullscreen!=1u || g->name_ok!=1u || g->linear_xrgb!=1u ||
    g->clock_seen!=1u || g->clock_id!=1u || g->peer_pid!=LV_PARENT_PID || g->peer_uid!=1000u || g->seats!=1u ||
    (g->config_width && g->config_width!=1080u) || (g->config_height && g->config_height!=1920u))return -ENOTSUP;
 return 0;
}
int lv_render_valid(const struct lx_result *r)
{
 static const uint32_t features[]={0xe02c7eca,0xe9399eff,0xfe1fb2db,0xceff0080,0x10000005,0,0x20000,0,0,0,0,0,0};
 const struct lm_result *o;if(!r)return -EINVAL;o=&r->owner;
 if(r->state!=LT_COMPLETED || r->stage!=15 || r->error || r->cleanup_error || r->release_error ||
    r->submit_attempts!=1 || r->source_imports!=1 || r->target_imports!=1 || r->source_reads!=2 ||
    r->source_crc!=2022052628u || !r->fence_checked || r->fence_status!=1 || !r->pixel_match || !r->source_unchanged ||
    r->bytes_compared!=11412992u || r->packet_words!=1774u || r->bands!=120u || ld_validate(&r->source) ||
    o->stage!=11 || o->owner_allocations!=1 || o->owner_mappings!=1 || o->prime_exports!=1 ||
    o->allocation.width!=1920 || o->allocation.height!=1081 || o->allocation.bpp!=32 || o->allocation.pitch!=7680 ||
    o->allocation.size!=LM_LOGICAL_BYTES || o->fd_bytes!=LM_TARGET_BYTES || !o->storage_inode ||
    o->write_start!=1 || o->write_end!=1 || o->read_start!=1 || o->read_end!=1 ||
    o->view[0].bytes!=LM_TARGET_BYTES || o->view[0].crc32!=1755748580u || o->view[0].mismatches || o->view[0].guard_mismatches || !o->view[0].match ||
    o->identity.model!=0x520 || o->identity.revision!=0x5341 || o->identity.product!=0x5202 || o->identity.customer || o->identity.eco ||
    o->identity.core>=ETNA_MAX_PIPES || memcmp(o->identity.features,features,sizeof(features)))return -EBADMSG;
 return 0;
}
int lv_release_allowed(const struct lv_lease *l)
{
 /* Presented/frame callback/known GPU fence ALONE never retire a committed
  * consumer. Also require its actual buffer release and detached-sync ack. */
 return l && l->render_held && (!l->commit_attempted || (l->buffer_released && l->detach_acknowledged && l->role_removed_acknowledged));
}
