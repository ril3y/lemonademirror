/* SPDX-License-Identifier: MIT */
#ifndef LV_VISIBLE_H
#define LV_VISIBLE_H
#include "../native-decoded/native.h"
#define LV_CASE 0x00090001u
#define LV_PARENT_PID 8462u
#define LV_XRGB 0x34325258u
struct lv_gates {
 uint32_t globals,outputs,width,height,refresh,scale,transform;
 uint32_t configured,config_width,config_height,fullscreen,name_ok,linear_xrgb,clock_seen,clock_id,peer_pid,peer_uid,seats;
};
struct lv_lease {int render_held,commit_attempted,buffer_released,detach_acknowledged,role_removed_acknowledged;};
int lv_preflight(const struct lv_gates *);
int lv_render_valid(const struct lx_result *);
int lv_release_allowed(const struct lv_lease *);
int lv_render_held(struct lx_context *,struct lx_result *);
#endif
