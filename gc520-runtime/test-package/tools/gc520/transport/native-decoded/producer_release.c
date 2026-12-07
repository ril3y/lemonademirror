/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include "native.h"
#include "../decoded/gst_producer.h"
#include <errno.h>
#include <sys/mman.h>
#include <unistd.h>
int lx_gst_release(void *user)
{
 struct ld_gst *p=user;int e=0;
 if(p->released)return -EALREADY;
 p->released=1;
 if(p->mapping){if(munmap(p->mapping,(size_t)p->description.fd_bytes)){p->unmap_error=-errno;e=p->unmap_error;}else p->mapping=NULL;}
 if(p->dmabuf_fd>=0){int fd=p->dmabuf_fd;p->dmabuf_fd=-1;if(close(fd) && !e)e=-errno;}
 if(p->sample){gst_sample_unref(p->sample);p->sample=NULL;}
 if(p->pipeline && gst_element_set_state(p->pipeline,GST_STATE_NULL)!=GST_STATE_CHANGE_SUCCESS){
  p->stop_error=-EIO;return e?e:-EIO; /* retain graph+userdata until process exit */
 }
 if(p->pipeline){gst_object_unref(p->pipeline);p->pipeline=NULL;}
 for(unsigned i=0;i<4;++i)if(p->loose[i]){gst_object_unref(p->loose[i]);p->loose[i]=NULL;}
 if(p->input_fd>=0){int fd=p->input_fd;p->input_fd=-1;if(close(fd) && !e)e=-errno;}
 return e;
}
