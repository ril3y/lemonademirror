/* SPDX-License-Identifier: MIT */
#ifndef VP_STREAM_PROVIDER_H
#define VP_STREAM_PROVIDER_H
#include "../visible-ring/ring.h"
#include "../decoded/gst_producer.h"
struct vp_gst {
 struct ld_gst b;
 uint32_t expected_index,pushed,pulled,released_samples,release_calls;
 uint64_t last_pts,last_generation;
 int started,active,eos,finished;
};
void vp_gst_init(struct vp_gst *,struct vr_producer *);
int vp_gst_expect(struct vp_gst *,uint32_t);
int vp_gst_finish(struct vp_gst *,int);
#endif
