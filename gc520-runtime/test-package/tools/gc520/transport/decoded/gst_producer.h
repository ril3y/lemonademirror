/* SPDX-License-Identifier: MIT */
#ifndef LD_GST_PRODUCER_H
#define LD_GST_PRODUCER_H
#include "decoded.h"
#include <gst/gst.h>
#include <gst/app/gstappsink.h>
struct ld_gst {
    GstElement *pipeline,*loose[4],*sink;
    GstSample *sample;
    struct ld_source description;
    int input_fd,dmabuf_fd,released,allocation_queries;
    void *mapping;
    unsigned stage,read_start,read_end,readbacks;
    int sync_error,unmap_error,stop_error;
    uint32_t metadata_width,metadata_height;
    char input_sha256[65],decoded_sha256[65],caps[1024],media_path[128],error_message[256];
};
void ld_gst_init(struct ld_gst *,struct ld_producer *);
#endif
