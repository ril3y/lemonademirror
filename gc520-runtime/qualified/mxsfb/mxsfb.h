/* SPDX-License-Identifier: MIT */
#ifndef LM_MXSFB_H
#define LM_MXSFB_H
#include "../decoded/decoded.h"
#define LM_CASE 0x00080001u
#define LM_LOGICAL_BYTES (7680u*1081u)
#define LM_TARGET_BYTES ((LM_LOGICAL_BYTES+4095u)&~4095u)
struct lm_owner_ops {
 void *user;
 int (*open)(void *,const char *);
 int (*request)(void *,int,unsigned long,void *);
 int (*map)(void *,int,uint64_t,size_t,void **);
 int (*unmap)(void *,void *,size_t);
 int (*close)(void *,int);
 int (*extent)(void *,int,uint64_t *,uint64_t *,uint64_t *);
 int (*sync)(void *,int,uint64_t);
 void (*barrier)(void *);
};
struct lm_result {
 enum lt_state state;int error,cleanup_error,fence_checked,fence_status,pixel_match;
 uint32_t stage,submit_attempts,source_allocations,source_mappings,owner_allocations,owner_mappings,prime_exports,prime_imports;
 uint32_t write_start,write_end,read_start,read_end,bytes_compared,packet_words,bands;
 struct drm_mode_create_dumb allocation;
 uint64_t fd_bytes,storage_device,storage_inode;
 struct ld_result identity;struct lp_view view[2];
};
struct lm_context {
 struct lp_context gpu;struct lm_owner_ops owner;
 int owner_fd,export_fd,used;uint32_t owner_handle;void *owner_map;
};
void lm_init(struct lm_context *,const struct lt_ops *,const struct lm_owner_ops *);
int lm_execute(struct lm_context *,struct lm_result *);
int lm_cleanup(struct lm_context *);
int lm_json(const struct lm_result *,int synthetic);
const struct lm_owner_ops *lm_linux_owner(void);
#endif
