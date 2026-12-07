/* SPDX-License-Identifier: MIT */
/* CPU-only callback/IPC-state stubs. Device main and unused adapter functions
 * are discarded at link; no socket, GPU, codec or Wayland connection exists. */
#define _GNU_SOURCE
#include <poll.h>
#include <time.h>
static int fake_clock_gettime(clockid_t,struct timespec *);
static int fake_poll(struct pollfd *,nfds_t,int);
#define poll fake_poll
#define clock_gettime fake_clock_gettime
#define VP_NO_MAIN 1
#include "device.c"
#undef poll
#undef clock_gettime
#undef main
static unsigned clock_calls,fail_clock_at;
static unsigned checks,dispatch_calls,prepare_calls,cancel_calls,flush_calls,read_calls,poll_calls;
static int dispatch_error,read_error,flush_block,interrupt_once;
static uint32_t ready;
static struct client *teardown;static struct vp_client *stream;
static unsigned pending_sync,sync_count,event_count,events[32],surface_gone,release_sent,fail_role_wait,early_release;
const struct wl_interface wl_callback_interface={"mock_callback",1,0,NULL,0,NULL};
const struct wl_interface wl_output_interface={"wl_output_interface",1,0,NULL,0,NULL};
const struct wl_interface wl_compositor_interface={"wl_compositor_interface",1,0,NULL,0,NULL};
const struct wl_interface xdg_wm_base_interface={"xdg_wm_base_interface",1,0,NULL,0,NULL};
const struct wl_interface zwp_linux_dmabuf_v1_interface={"zwp_linux_dmabuf_v1_interface",1,0,NULL,0,NULL};
const struct wl_interface wp_presentation_interface={"wp_presentation_interface",1,0,NULL,0,NULL};

static void event(unsigned value){if(event_count>=32)abort();events[event_count++]=value;}

static short requested_events;
#define CHECK(c) do{++checks;if(!(c)){fprintf(stderr,"mock failure line %d\n",__LINE__);exit(2);}}while(0)
static int fake_clock_gettime(clockid_t id,struct timespec *t)
{
 if(id!=CLOCK_MONOTONIC)abort();
 ++clock_calls;
 if(clock_calls==fail_clock_at){errno=EIO;return -1;}
 t->tv_sec=(time_t)(100u+clock_calls/1000u);t->tv_nsec=(long)(clock_calls%1000u)*1000000L;return 0;
}
int wl_display_dispatch_pending(struct wl_display *d)
{
 (void)d;++dispatch_calls;if(dispatch_error)return -1;
 if(teardown){
  if(pending_sync){pending_sync=0;++sync_count;event(20u+sync_count);sync_done(teardown,(struct wl_callback *)(uintptr_t)22,0);}
  else if(surface_gone && teardown->lease.role_removed_acknowledged && stream){
   if(fail_role_wait)return -1;
   for(unsigned i=0;i<2;++i)if(!stream->buffers[i].free){
    CHECK(stream->buffers[i].proxy!=NULL);vp_buffer_release(&stream->buffers[i],stream->buffers[i].proxy);release_sent|=1u<<i;event(30u+i);break;
   }
  }
 }
 return 0;
}
int wl_display_prepare_read(struct wl_display *d){(void)d;++prepare_calls;return 0;}
int wl_display_flush(struct wl_display *d){(void)d;++flush_calls;if(flush_block){errno=EAGAIN;return -1;}return 0;}
void wl_display_cancel_read(struct wl_display *d){(void)d;++cancel_calls;}
int wl_display_get_fd(struct wl_display *d){(void)d;return 91;}
int wl_display_read_events(struct wl_display *d){(void)d;++read_calls;ready=1;return read_error?-1:0;}
static int fake_poll(struct pollfd *fds,nfds_t count,int timeout)
{(void)timeout;++poll_calls;if(count!=1 || fds[0].fd!=91)abort();requested_events=fds[0].events;
 if(interrupt_once){interrupt_once=0;errno=EINTR;return -1;}fds[0].revents=POLLIN;return 1;}
uint32_t wl_proxy_get_version(struct wl_proxy *p){(void)p;return 1;}
void wl_proxy_destroy(struct wl_proxy *p){(void)p;}
int wl_proxy_add_listener(struct wl_proxy *p,void (**implementation)(void),void *data)
{(void)implementation;(void)data;if(teardown && p==(struct wl_proxy *)(uintptr_t)22){pending_sync=1;return 0;}return -1;}

struct wl_proxy *wl_proxy_marshal_flags(struct wl_proxy *proxy,uint32_t opcode,const struct wl_interface *interface,uint32_t version,uint32_t flags,...)
{
 (void)interface;(void)version;(void)flags;
 if(!teardown)return NULL;
 if(proxy==(struct wl_proxy *)teardown->display){CHECK(opcode==WL_DISPLAY_SYNC);event(10u+sync_count);return (struct wl_proxy *)(uintptr_t)22;}
 if(proxy==(struct wl_proxy *)(uintptr_t)11){
  if(opcode==WL_SURFACE_ATTACH)event(1);
  else if(opcode==WL_SURFACE_COMMIT)event(2);
  else if(opcode==WL_SURFACE_DESTROY){event(5);surface_gone=1;}
  else abort();
 }else if(proxy==(struct wl_proxy *)(uintptr_t)12){event(3);CHECK(!release_sent || early_release);}
 else if(proxy==(struct wl_proxy *)(uintptr_t)13){event(4);}
 else if(proxy==(struct wl_proxy *)(uintptr_t)14){event(6);CHECK(release_sent&1u);}
 else if(proxy==(struct wl_proxy *)(uintptr_t)24){event(7);CHECK(release_sent&2u);}
 else if(proxy==(struct wl_proxy *)(uintptr_t)31){event(8);}
 else abort();
 return NULL;
}
static void reset_stub(void)
{clock_calls=fail_clock_at=0;dispatch_error=read_error=flush_block=interrupt_once=0;ready=0;stopped=0;dispatch_calls=prepare_calls=cancel_calls=flush_calls=read_calls=poll_calls=0;requested_events=0;teardown=NULL;stream=NULL;pending_sync=sync_count=event_count=surface_gone=release_sent=fail_role_wait=early_release=0;}
static void setup_stream(struct vp_client *v,struct vr_context *c,struct vp_gst *p)
{
 *v=(struct vp_client){0};*c=(struct vr_context){0};*p=(struct vp_gst){0};stream=v;v->ring=c;v->producer=p;teardown=&v->b;
 v->b.display=(struct wl_display *)(uintptr_t)15;v->b.surface=(struct wl_surface *)(uintptr_t)11;
 v->b.top=(struct xdg_toplevel *)(uintptr_t)12;v->b.xdg=(struct xdg_surface *)(uintptr_t)13;v->b.lease.commit_attempted=1;
 for(unsigned i=0;i<2;++i){v->buffers[i]=(struct vp_buffer){v,i,(struct wl_buffer *)(uintptr_t)(14u+10u*i),0,i,0};
  c->slots[i].phase=VR_CONSUMER;c->slots[i].generation=i+1u;c->slots[i].commits=1;}
}
int main(void)
{
 struct vp_client v;struct vr_context c;struct vp_gst p;unsigned normal_clocks;
 static const unsigned expected[]={1,2,10,21,3,4,5,11,22,30,31,6,7,12,23};
 (void)&vp_run;reset_stub();setup_stream(&v,&c,&p);CHECK(vp_detach(&v)==0);
 CHECK(event_count==sizeof(expected)/sizeof(expected[0]) && !memcmp(events,expected,sizeof(expected)));
 CHECK(v.b.roles_destroyed && v.b.lease.role_removed_acknowledged && v.b.restored_sync && v.buffer_objects_destroyed);
 CHECK(c.slots[0].phase==VR_FREE && c.slots[1].phase==VR_FREE && c.slots[0].releases==1 && c.slots[1].releases==1);
 CHECK(!c.cleanup_called && !p.finished && !v.buffers[0].proxy && !v.buffers[1].proxy);
 CHECK(v.frames[0].release_ns<v.frames[1].release_ns && v.frames[0].release_ns>v.b.role_ack_ns);
 normal_clocks=clock_calls;
 for(unsigned at=1;at<=normal_clocks;++at){reset_stub();setup_stream(&v,&c,&p);fail_clock_at=at;CHECK(vp_detach(&v)!=0 || v.b.event_clock_error);
  CHECK(!c.cleanup_called && !p.finished);}
 reset_stub();setup_stream(&v,&c,&p);early_release=1;vp_buffer_release(&v.buffers[0],v.buffers[0].proxy);release_sent=1;
 CHECK(vp_detach(&v)==0 && c.slots[0].releases==1 && c.slots[1].releases==1);
 reset_stub();setup_stream(&v,&c,&p);fail_role_wait=1;CHECK(vp_detach(&v)==-EIO);
 CHECK(v.buffers[0].proxy && v.buffers[1].proxy && !c.cleanup_called && !p.finished);
 CHECK(vr_cleanup(&c)==-EBUSY && !c.cleanup_called);
 reset_stub();setup_stream(&v,&c,&p);vp_buffer_release(&v.buffers[0],v.buffers[0].proxy);CHECK(c.slots[0].releases==1);
 vp_buffer_release(&v.buffers[0],v.buffers[0].proxy);CHECK(v.b.fatal==-EPROTO && c.slots[0].releases==1);
 reset_stub();setup_stream(&v,&c,&p);v.b.output=(struct wl_output *)(uintptr_t)20;
 v.frames[0]=(struct vp_feedback){.owner=&v,.index=0,.proxy=(struct wp_presentation_feedback *)(uintptr_t)31};
 vp_sync_output(&v.frames[0],v.frames[0].proxy,v.b.output);vp_presented(&v.frames[0],v.frames[0].proxy,0,100,1,16666666,0,99,15);
 CHECK(v.presented_total==1 && v.frames[0].done && v.frames[0].kind==15 && v.frames[0].sequence==99 && !v.b.fatal);
 (void)&vp_wait_frame;
 CHECK(vp_report(&v,0,0)==0);
 fprintf(stderr,"{\"stream_adapter_mock_assertions\":%u,\"device_execution\":false,\"Wayland_connection\":false}\n",checks);
 return 0;
}
