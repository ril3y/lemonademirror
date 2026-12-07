/* SPDX-License-Identifier: MIT */
#ifndef VR_RING_H
#define VR_RING_H
#include "../native-decoded/native.h"
#define VR_SLOTS 2u
#define VR_COUNT 33u
#define VR_CORPUS 32u
enum vr_phase {VR_FREE,VR_WRITING,VR_READY,VR_CONSUMER};
struct vr_prediction {uint32_t source_crc,target_crc;};
struct vr_producer {
 void *user;
 int (*acquire)(void *,uint32_t,struct ld_source *,uint64_t *,uint64_t *);
 int (*snapshot)(void *,const struct ld_source *,uint8_t *,size_t);
 int (*release)(void *);
 int (*finish)(void *,int);
};
struct vr_frame {
 uint32_t index,slot,stage;uint64_t pts,generation;
 struct ld_source source;
 uint64_t acquire_begin_ns,source_ready_ns,submit_ns,fence_ns,source_retired_ns;
 uint64_t owner_read_begin_ns,owner_read_end_ns,compare_end_ns,source_snapshot_end_ns;
 uint32_t source_crc,target_crc,mismatches,guard_mismatches;
 int fence_status,pixel_match,source_unchanged,error;
};
struct vr_slot {
 struct lm_context owner;struct lm_result result;
 enum vr_phase phase;uint32_t generation,commits,releases;
};
struct vr_context {
 struct vr_slot slots[VR_SLOTS];struct vr_producer producer;
 const struct vr_prediction *predictions;struct ld_source source;
 struct lt_packet packet;struct vr_frame frames[VR_COUNT];
 uint8_t *before,*after,*expected,*target_readback;uint64_t last_ns;
 int used,setup_complete,failed,error,quarantined,pending,acquire_attempted,cleanup_called,finish_called,render_fd;
 uint32_t pending_index,pending_slot,next_index,submissions,source_imports,source_releases,render_opens,render_close_calls;
};
void vr_init(struct vr_context *,const struct lt_ops *,const struct lm_owner_ops[VR_SLOTS],const struct vr_producer *,const struct vr_prediction[VR_CORPUS],uint8_t *,uint8_t *,uint8_t *,uint8_t *);
int vr_setup(struct vr_context *);
/* May prepare metadata/import while target is CONSUMER; never writes it. */
int vr_prefetch(struct vr_context *,uint32_t,uint32_t);
int vr_draw(struct vr_context *,uint32_t);
/* Mark before possibly uncertain Wayland wire submission. */
int vr_commit(struct vr_context *,uint32_t);
int vr_release(struct vr_context *,uint32_t,uint32_t);
/* Caller must first remove roles and observe ALL outstanding releases.
 * No device transport/Wayland adapter is supplied by this foundation. */
int vr_cleanup(struct vr_context *);
#endif
