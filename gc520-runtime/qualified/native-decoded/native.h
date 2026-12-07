/* SPDX-License-Identifier: MIT */
#ifndef LX_NATIVE_H
#define LX_NATIVE_H
#include "../mxsfb/mxsfb.h"
#define LX_CASE 0x00080002u
struct lx_context {
 struct lm_context target;struct ld_producer producer;struct ld_source source;
 int acquire_attempted,release_called,release_error,used;
 uint8_t *before,*after,*expected;struct lt_packet packet;
};
struct lx_result {
 enum lt_state state;int error,cleanup_error,release_error,fence_checked,fence_status,pixel_match,source_unchanged;
 uint32_t stage,submit_attempts,source_imports,target_imports,source_reads,source_crc,bytes_compared,packet_words,bands;
 struct lm_result owner;struct ld_source source;
};
int lx_owner_prepare(struct lm_context *,struct lm_result *);
void lx_init(struct lx_context *,const struct lt_ops *,const struct lm_owner_ops *,const struct ld_producer *,uint8_t *,uint8_t *,uint8_t *);
int lx_execute(struct lx_context *,struct lx_result *);
int lx_cleanup(struct lx_context *);
int lx_gst_release(void *);
#endif
