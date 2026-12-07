/* SPDX-License-Identifier: MIT */
#ifndef LQ_TIMING_H
#define LQ_TIMING_H
#include "../stream/stream.h"
#define LQ_CASE 0x00070003u
struct lq_producer {
 void *user;
 int (*acquire)(void *,uint32_t,struct ld_source *,uint64_t *,uint64_t *);
 int (*snapshot)(void *,const struct ld_source *,uint8_t *,size_t);
 int (*release)(void *);
 int (*finish)(void *,int);
};
struct lq_frame {
 uint32_t index,stage;int checked,fence_checked,fence_status,error,cleanup_error;
 int source_unchanged,pixel_match;
 uint32_t source_crc,target_crc,mismatches,guard_mismatches;
 uint64_t pts,generation,acquire_start,acquired,ready,submitted,submit_return,completed,retired;
 struct ld_source source;
};
struct lq_result {
 enum lt_state state;int error,cleanup_error,finish_called;
 uint32_t attempted,completed,retired,imports,releases,allocated,mapped,reused,unique,diagnostic_frames;
 uint64_t bytes_compared,start,end;
 struct ld_result identity;
 struct lq_frame frames[LS_COUNT];
};
struct lq_context {
 struct lp_context gpu;struct lq_producer producer;struct ld_source source;
 struct lt_packet packet;
 int used,acquired;
 uint8_t *before,*after,*expected;
};
void lq_init(struct lq_context *,const struct lt_ops *,const struct lq_producer *,uint8_t *,uint8_t *,uint8_t *);
int lq_run(struct lq_context *,struct lq_result *);
#endif
