/* SPDX-License-Identifier: MIT */
#ifndef GP_MEDIA_H
#define GP_MEDIA_H
#include "lumenos-gc520.h"
#include "../qualified/decoded/decoded.h"
#include <gst/gst.h>
#include <gst/app/gstappsink.h>
struct gp_media {
 GstElement *pipeline,*loose[4],*sink;GstSample *sample;
 int input_fd,dmabuf_fd,released,allocation_queries,started,active,eos,finished,stop_error;
 uint64_t index,pts,generation;
 char error_message[256];
};
void gp_media_init(struct gp_media *,int,struct lumenos_gc520_producer *);
#endif
