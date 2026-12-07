/* SPDX-License-Identifier: MIT */
#ifndef LS_GST_H
#define LS_GST_H
#include "stream.h"
#include "../decoded/gst_producer.h"
struct ls_gst {
    struct ld_gst b;
    uint32_t expected_index,pushed,pulled,released_samples,release_calls;
    uint64_t last_pts,last_generation;
    int started,active,eos,finished;
};
void ls_gst_init(struct ls_gst *,struct ld_producer *);
int ls_gst_expect(struct ls_gst *,uint32_t);
int ls_gst_finish(struct ls_gst *,int);
#endif
