/* SPDX-License-Identifier: MIT */
#ifndef VC_RING_H
#define VC_RING_H
#include "../native-decoded/native.h"
#define VC_SLOTS 2u
#define VC_COUNT 333u
#define VC_CORPUS 32u
enum vc_phase {VC_FREE,VC_WRITING,VC_READY,VC_CONSUMER};
struct vc_prediction {uint32_t source_crc,target_crc;};
struct vc_producer {
 void *user;
 /* -EAGAIN MUST mean no sample/fd/lease acquired; every other partial error
  * is retained until idempotent release. Actual adapter must enforce this. */
 int (*acquire)(void *,uint32_t,struct ld_source *,uint64_t *,uint64_t *);
 int (*snapshot)(void *,const struct ld_source *,uint8_t *,size_t);
 int (*release)(void *);
 int (*finish)(void *,int);
};
struct vc_frame {
 uint32_t index,slot,stage;uint64_t pts,generation;
 struct ld_source source;
 uint64_t acquire_begin_ns,source_ready_ns,submit_ns,fence_ns,source_retired_ns;
 uint64_t owner_read_begin_ns,owner_read_end_ns,compare_end_ns,source_snapshot_end_ns;
 uint32_t source_crc,target_crc,mismatches,guard_mismatches;
 uint32_t diagnostic,acquire_attempts;
 int fence_status,pixel_match,source_unchanged,error;
};
struct vc_slot {
 struct lm_context owner;struct lm_result result;
 enum vc_phase phase;uint32_t generation,commits,releases;
};
struct vc_context {
 struct vc_slot slots[VC_SLOTS];struct vc_producer producer;
 const struct vc_prediction *predictions;struct ld_source source;
 struct lt_packet packet;struct vc_frame frames[VC_COUNT];
 uint8_t *before,*after,*expected,*target_readback;uint64_t last_ns;
 int used,setup_complete,failed,error,quarantined,pending,acquire_attempted,cleanup_called,finish_called,render_fd;
 uint32_t pending_index,pending_slot,next_index,submissions,source_imports,source_releases,render_opens,render_close_calls;
};
void vc_init(struct vc_context *,const struct lt_ops *,const struct lm_owner_ops[VC_SLOTS],const struct vc_producer *,const struct vc_prediction[VC_CORPUS],uint8_t *,uint8_t *,uint8_t *,uint8_t *);
int vc_setup(struct vc_context *);
/* May prepare metadata/import while target is CONSUMER; never writes it. */
int vc_prefetch(struct vc_context *,uint32_t,uint32_t);
int vc_draw(struct vc_context *,uint32_t);
/* Mark before possibly uncertain Wayland wire submission. */
int vc_commit(struct vc_context *,uint32_t);
int vc_release(struct vc_context *,uint32_t,uint32_t);
/* Caller must first remove roles and observe ALL outstanding releases.
 * No device transport/Wayland adapter is supplied by this foundation. */
int vc_cleanup(struct vc_context *);
#endif
