/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include "native.h"
#include "../decoded/gst_producer.h"
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static unsigned checks,unmaps,closes,mini_unref,object_unref,stops,bad;
static int stop_result,unmap_error,close_error;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"FAIL line%d %s\n",__LINE__,#x);return 1;}}while(0)
int __wrap_munmap(void *,size_t);
int __wrap_close(int);
void __wrap_gst_mini_object_unref(GstMiniObject *);
void __wrap_gst_object_unref(gpointer);
GstStateChangeReturn __wrap_gst_element_set_state(GstElement *,GstState);
int __wrap_munmap(void *p,size_t n){++unmaps;if(p!=(void *)(uintptr_t)0x10000 || n!=4096)++bad;
 if(unmap_error){errno=EIO;return -1;}return 0;}
int __wrap_close(int fd){++closes;if(fd!=40 && fd!=41)++bad;if(fd==41 && !object_unref)++bad;
 if(fd==close_error){errno=EIO;return -1;}return 0;}
void __wrap_gst_mini_object_unref(GstMiniObject *p){++mini_unref;if(p!=(GstMiniObject *)(uintptr_t)2)++bad;}
void __wrap_gst_object_unref(gpointer p){++object_unref;if((uintptr_t)p!=1 && ((uintptr_t)p<3 || (uintptr_t)p>6))++bad;}
GstStateChangeReturn __wrap_gst_element_set_state(GstElement *p,GstState state)
{++stops;if(p!=(GstElement *)(uintptr_t)1 || state!=GST_STATE_NULL || mini_unref!=1)++bad;return (GstStateChangeReturn)stop_result;}
static void setup(struct ld_gst *p)
{
 memset(p,0,sizeof(*p));p->mapping=(void *)(uintptr_t)0x10000;p->description.fd_bytes=4096;p->dmabuf_fd=40;p->input_fd=41;
 p->pipeline=(GstElement *)(uintptr_t)1;p->sample=(GstSample *)(uintptr_t)2;
 for(unsigned i=0;i<4;++i)p->loose[i]=(GstElement *)(uintptr_t)(3u+i);
 unmaps=closes=mini_unref=object_unref=stops=bad=0;stop_result=GST_STATE_CHANGE_SUCCESS;unmap_error=close_error=0;
}
int main(void)
{
 struct ld_gst p;unsigned calls;
 setup(&p);CHECK(!lx_gst_release(&p));CHECK(unmaps==1 && closes==2 && mini_unref==1 && object_unref==5 && stops==1 && !bad);
 CHECK(p.released && !p.pipeline && !p.sample && !p.mapping && p.dmabuf_fd==-1 && p.input_fd==-1 && !p.stop_error);
 calls=unmaps+closes+mini_unref+object_unref+stops;CHECK(lx_gst_release(&p)==-EALREADY && unmaps+closes+mini_unref+object_unref+stops==calls);
 for(int result=0;result<=3;++result){if(result==GST_STATE_CHANGE_SUCCESS)continue;
  setup(&p);stop_result=result;CHECK(lx_gst_release(&p)==-EIO);
  CHECK(p.stop_error==-EIO && p.released && p.pipeline==(GstElement *)(uintptr_t)1 && p.input_fd==41 && p.loose[0] && p.loose[3]);
  CHECK(!object_unref && mini_unref==1 && closes==1 && unmaps==1 && stops==1 && !bad);
  calls=unmaps+closes+mini_unref+object_unref+stops;CHECK(lx_gst_release(&p)==-EALREADY && unmaps+closes+mini_unref+object_unref+stops==calls);
 }
 setup(&p);unmap_error=1;CHECK(lx_gst_release(&p)==-EIO && p.unmap_error==-EIO && p.mapping && !p.pipeline && closes==2 && !bad);
 for(int fd=40;fd<=41;++fd){setup(&p);close_error=fd;CHECK(lx_gst_release(&p)==-EIO && !p.pipeline && p.dmabuf_fd==-1 && p.input_fd==-1 && closes==2 && !bad);}
 printf("{\"pass\":true,\"assertions\":%u,\"device_execution\":false,\"all_GStreamer_and_syscalls_linker_wrapped\":true}\n",checks);return 0;
}
