/* SPDX-License-Identifier: MIT */
/* CPU-only callback/IPC-state stubs. Device main and unused adapter functions
 * are discarded at link; no socket, GPU, codec or Wayland connection exists. */
#define _GNU_SOURCE
#include <poll.h>
#include <time.h>
static int fake_clock_gettime(clockid_t,struct timespec *);
static int fake_poll(struct pollfd *,nfds_t,int);
#define main unused_visible_device_main
#define poll fake_poll
#define clock_gettime fake_clock_gettime
#include "client.c"
#undef poll
#undef clock_gettime
#undef main
static unsigned clock_calls,fail_clock_at;
static unsigned checks,dispatch_calls,prepare_calls,cancel_calls,flush_calls,read_calls,poll_calls;
static int dispatch_error,read_error,flush_block,interrupt_once;
static uint32_t ready;
static struct client *teardown;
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
  else if(surface_gone && teardown->lease.role_removed_acknowledged && !release_sent){
   if(fail_role_wait)return -1;
   CHECK(teardown->buffer!=NULL && teardown->lease.render_held);
   buffer_release(teardown,teardown->buffer);release_sent=1;event(30);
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
 else if(proxy==(struct wl_proxy *)(uintptr_t)14){event(6);CHECK(release_sent);}
 else abort();
 return NULL;
}
static void reset_stub(void)
{clock_calls=fail_clock_at=0;dispatch_error=read_error=flush_block=interrupt_once=0;ready=0;stopped=0;dispatch_calls=prepare_calls=cancel_calls=flush_calls=read_calls=poll_calls=0;requested_events=0;teardown=NULL;pending_sync=sync_count=event_count=surface_gone=release_sent=fail_role_wait=early_release=0;}
static void setup_teardown(struct client *p)
{
 *p=(struct client){0};teardown=p;p->display=(struct wl_display *)(uintptr_t)15;
 p->surface=(struct wl_surface *)(uintptr_t)11;p->top=(struct xdg_toplevel *)(uintptr_t)12;
 p->xdg=(struct xdg_surface *)(uintptr_t)13;p->buffer=(struct wl_buffer *)(uintptr_t)14;
 p->lease=(struct lv_lease){1,1,0,0,0};
}
static void teardown_checks(void)
{
 struct client p;unsigned normal_clocks;static const unsigned expected[]={1,2,10,21,3,4,5,11,22,30,6,12,23};
 reset_stub();setup_teardown(&p);CHECK(detach(&p)==0);CHECK(event_count==sizeof(expected)/sizeof(expected[0]));
 CHECK(!memcmp(events,expected,sizeof(expected)));CHECK(p.roles_destroyed && p.lease.role_removed_acknowledged && p.restored_sync);
 CHECK(p.buffer_releases==1 && p.lease.buffer_released && lv_release_allowed(&p.lease));
 CHECK(!p.top && !p.xdg && !p.surface && !p.buffer);CHECK(p.lease.render_held); /* no storage cleanup in detach */
 CHECK(p.detach_request_ns<p.detach_ack_ns && p.detach_ack_ns<p.role_request_begin_ns &&
       p.role_request_begin_ns<p.role_request_end_ns && p.role_request_end_ns<p.role_ack_ns &&
       p.role_ack_ns<p.release_event_ns && p.release_event_ns<p.final_sync_ack_ns);
 normal_clocks=clock_calls;
 for(unsigned at=1;at<=normal_clocks;++at){
  reset_stub();setup_teardown(&p);fail_clock_at=at;CHECK(detach(&p)!=0);
  CHECK(p.lease.render_held);if(!p.lease.buffer_released)CHECK(!lv_release_allowed(&p.lease));
 }
 reset_stub();setup_teardown(&p);early_release=1;release_sent=1;buffer_release(&p,p.buffer);
 CHECK(detach(&p)==0 && p.buffer_releases==1 && p.restored_sync && lv_release_allowed(&p.lease));
 CHECK(p.release_event_ns<p.role_request_begin_ns && p.role_request_end_ns<p.role_ack_ns);
 reset_stub();setup_teardown(&p);fail_role_wait=1;CHECK(detach(&p)==-EIO);
 CHECK(p.roles_destroyed && p.lease.detach_acknowledged && p.lease.role_removed_acknowledged && !p.restored_sync);
 CHECK(p.buffer!=NULL && !p.lease.buffer_released && !lv_release_allowed(&p.lease) && p.lease.render_held);
 reset_stub();setup_teardown(&p);dispatch_error=1;CHECK(detach(&p)==-EIO);
 CHECK(!p.roles_destroyed && !p.lease.detach_acknowledged && p.buffer!=NULL && !lv_release_allowed(&p.lease));
 reset_stub();
}
int main(void)
{
 struct client p={0};struct lx_context c={0};struct lx_result r={0};struct ld_gst producer={0};uint64_t end;
 teardown_checks();reset_stub();p.fatal=-ESTALE;ready=1;CHECK(pump(&p,0,&ready,0)==-ESTALE);CHECK(prepare_calls==0);
 p.fatal=0;stopped=1;CHECK(pump(&p,0,&ready,0)==-ECANCELED);stopped=0;CHECK(pump(&p,0,&ready,0)==0);
 ready=0;CHECK(pump(&p,0,&ready,0)==-ETIMEDOUT);CHECK(pump(&p,0,NULL,0)==0);
 CHECK(deadline(&end,1000000000u)==0);CHECK(pump(&p,end,&ready,0)==0);CHECK(read_calls==1 && prepare_calls==1 && poll_calls==1);
 reset_stub();flush_block=1;interrupt_once=1;CHECK(deadline(&end,1000000000u)==0);CHECK(pump(&p,end,&ready,0)==0);
 CHECK(cancel_calls==1 && poll_calls==2 && (requested_events&POLLOUT));
 reset_stub();read_error=1;CHECK(deadline(&end,1000000000u)==0);CHECK(pump(&p,end,&ready,0)==-EIO);
 reset_stub();dispatch_error=1;CHECK(pump(&p,0,&ready,1)==-EIO);
 reset_stub();p.fatal=-ENODEV;ready=1;CHECK(pump(&p,0,&ready,1)==0);p.fatal=0;
 p.lease.commit_attempted=1;p.commit_g.transform=1;geometry(&p,NULL,0,0,0,0,0,"","",1);CHECK(p.fatal==0);
 geometry(&p,NULL,0,0,0,0,0,"","",0);CHECK(p.fatal==-ESTALE);p.detaching=1;p.fatal=0;scale(&p,NULL,2);CHECK(p.fatal==0);
 p.seat_name=17;p.g.seats=1;removed(&p,NULL,17);CHECK(p.fatal==-ENODEV && p.g.seats==0);
 p.fatal=0;p.names[1]=19;p.g.outputs=1;p.g.globals=31;removed(&p,NULL,19);CHECK(p.g.outputs==0 && p.g.globals==29 && p.fatal==-ENODEV);
 {struct wl_array a={.size=1,.alloc=1,.data=&ready};p.fatal=0;configure(&p,NULL,1080,1920,&a);CHECK(p.fatal==-EPROTO);}
 p=(struct client){0};p.params_done=1;p.restored_sync=1;p.hold_complete=1;p.g.seats=1;p.kind=15;p.lease=(struct lv_lease){1,1,1,1,1};
 r.owner.identity.model=0x520;r.owner.identity.revision=0x5341;r.owner.identity.product=0x5202;r.owner.identity.features[0]=0xe02c7eca;
 memcpy(producer.input_sha256,"test-input",11);memcpy(producer.error_message,"quote\" newline\n",16);producer.released=1;
 CHECK(report(&p,&c,&r,&producer,0,0)==0);
 fprintf(stderr,"{\"adapter_mock_assertions\":%u,\"device_execution\":false,\"Wayland_connection\":false}\n",checks);
 return 0;
}
