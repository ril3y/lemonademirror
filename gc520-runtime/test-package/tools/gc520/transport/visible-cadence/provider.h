/* SPDX-License-Identifier: MIT */
#ifndef VT_STREAM_PROVIDER_H
#define VT_STREAM_PROVIDER_H
#include "../cadence-ring/ring.h"
#include "../decoded/gst_producer.h"
struct vt_gst {
 struct ld_gst b;
 uint32_t expected_index,pushed,pulled,released_samples,release_calls;
 uint64_t last_pts,last_generation;
 int started,active,eos,finished;
};
void vt_gst_init(struct vt_gst *,struct vc_producer *);
int vt_gst_expect(struct vt_gst *,uint32_t);
int vt_gst_finish(struct vt_gst *,int);
#endif
