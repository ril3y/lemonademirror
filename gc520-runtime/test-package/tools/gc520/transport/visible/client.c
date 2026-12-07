/* SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include "visible.h"
#include "../decoded/gst_producer.h"
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#include "presentation-time-client-protocol.h"
#include "linux-dmabuf-client-protocol.h"
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
_Static_assert(WL_OUTPUT_TRANSFORM_90==1,"protocol transform");
_Static_assert(WP_PRESENTATION_FEEDBACK_KIND_ZERO_COPY==8,"protocol zero-copy bit");
_Static_assert(WP_PRESENTATION_FEEDBACK_KIND_HW_COMPLETION==4,"protocol hardware completion");
struct client {
 struct lv_gates g,commit_g;
 struct lv_lease lease;
 struct wl_display *display;struct wl_registry *registry;struct wl_compositor *compositor;struct wl_output *output;
 struct xdg_wm_base *wm;struct zwp_linux_dmabuf_v1 *dmabuf;struct wp_presentation *presentation;
 struct wl_surface *surface;struct xdg_surface *xdg;struct xdg_toplevel *top;
 struct zwp_linux_buffer_params_v1 *params;struct wl_buffer *buffer;struct wp_presentation_feedback *feedback;struct wl_callback *sync;
 uint32_t names[5],pending_width,pending_height,pending_fullscreen;
 uint32_t sync_done,params_done,params_failed,buffer_releases,presented,discarded,sync_outputs,kind,refresh_ns;
 uint64_t timestamp_ns,sequence;
 uint64_t presented_event_ns,release_event_ns,sync_event_ns,detach_request_ns,detach_ack_ns;
 uint64_t role_request_begin_ns,role_request_end_ns,role_ack_ns,final_sync_ack_ns;
 int event_clock_error;
 uint32_t seat_name;int detaching;
 int roles_destroyed;
 int fatal,restored_sync,cleanup_error,render_attempted,hold_complete;
};
static volatile sig_atomic_t stopped;
static void stop_signal(int sig){(void)sig;stopped=1;}
static int now(uint64_t *out)
{
 struct timespec t;*out=0;if(clock_gettime(CLOCK_MONOTONIC,&t))return errno?-errno:-EIO;
 if(t.tv_sec<0 || (uint64_t)t.tv_sec>(UINT64_MAX-999999999u)/1000000000u)return -EOVERFLOW;
 *out=(uint64_t)t.tv_sec*1000000000u+(uint64_t)t.tv_nsec;return 0;
}
static int deadline(uint64_t *out,uint64_t duration)
{int e=now(out);if(e)return e;if(*out>UINT64_MAX-duration)return -EOVERFLOW;*out+=duration;return 0;}
static void stamp_event(struct client *p,uint64_t *out)
{int e=now(out);if(e){p->event_clock_error=e;p->fatal=e;}}
/* No blocking roundtrip: every read/flush/poll has an absolute monotonic bound.
 * Cleanup may ignore an output/user-stop gate, never a dead IPC connection. */
static int pump(struct client *p,uint64_t end,const uint32_t *condition,int cleanup)
{
 for(;;){uint64_t stamp=0,delta;struct pollfd fd;int e,blocked=0;
  if(wl_display_dispatch_pending(p->display)<0)return -EIO;
  if(!cleanup && (p->fatal || stopped))return p->fatal?p->fatal:-ECANCELED;
  if(condition && *condition)return 0;
  e=now(&stamp);if(e)return e;if(stamp>=end)return condition?-ETIMEDOUT:0;
  if(wl_display_prepare_read(p->display)!=0)continue;
  if(wl_display_flush(p->display)<0){if(errno!=EAGAIN){wl_display_cancel_read(p->display);return -EIO;}blocked=1;}
  delta=(end-stamp+999999u)/1000000u;if(delta>1000u)delta=1000u;
  fd=(struct pollfd){wl_display_get_fd(p->display),(short)(POLLIN|(blocked?POLLOUT:0)),0};
  e=poll(&fd,1,(int)delta);
  if(e<0){wl_display_cancel_read(p->display);if(errno==EINTR)continue;return -errno;}
  if(fd.revents&(POLLERR|POLLHUP|POLLNVAL)){wl_display_cancel_read(p->display);return -EIO;}
  if(fd.revents&POLLIN){if(wl_display_read_events(p->display)<0)return -EIO;}
  else wl_display_cancel_read(p->display);
 }
}
static void sync_done(void *data,struct wl_callback *callback,uint32_t serial)
{struct client *p=data;(void)serial;stamp_event(p,&p->sync_event_ns);p->sync_done=1;if(p->sync==callback)p->sync=NULL;wl_callback_destroy(callback);}
static const struct wl_callback_listener sync_listener={sync_done};
static int synchronize(struct client *p,int cleanup)
{
 uint64_t end;int e;if(p->sync)return -EPROTO;p->sync_done=0;
 p->sync=wl_display_sync(p->display);if(!p->sync || wl_callback_add_listener(p->sync,&sync_listener,p))return -ENOMEM;
 e=deadline(&end,2000000000ull);if(!e)e=pump(p,end,&p->sync_done,cleanup);return e?e:p->event_clock_error;
}
static void ping(void *data,struct xdg_wm_base *wm,uint32_t serial)
{(void)data;xdg_wm_base_pong(wm,serial);}
static const struct xdg_wm_base_listener wm_listener={ping};
static void geometry(void *data,struct wl_output *output,int32_t x,int32_t y,int32_t pw,int32_t ph,int32_t sub,const char *make,const char *model,int32_t transform)
{struct client *p=data;(void)output;(void)x;(void)y;(void)pw;(void)ph;(void)sub;(void)make;(void)model;if(p->lease.commit_attempted && !p->detaching && (uint32_t)transform!=p->commit_g.transform)p->fatal=-ESTALE;p->g.transform=(uint32_t)transform;}
static void mode(void *data,struct wl_output *output,uint32_t flags,int32_t width,int32_t height,int32_t refresh)
{struct client *p=data;(void)output;if(flags&WL_OUTPUT_MODE_CURRENT){if(p->lease.commit_attempted && !p->detaching && ((uint32_t)width!=1920 || (uint32_t)height!=1080 || (uint32_t)refresh!=60000))p->fatal=-ESTALE;p->g.width=(uint32_t)width;p->g.height=(uint32_t)height;p->g.refresh=(uint32_t)refresh;}}
static void output_done(void *data,struct wl_output *output){(void)data;(void)output;}
static void scale(void *data,struct wl_output *output,int32_t value){struct client *p=data;(void)output;if(p->lease.commit_attempted && !p->detaching && value!=1)p->fatal=-ESTALE;p->g.scale=(uint32_t)value;}
static void output_name(void *data,struct wl_output *output,const char *name){struct client *p=data;(void)output;p->g.name_ok=!strcmp(name,"LVDS-1")?1u:0u;if(!p->g.name_ok && p->lease.commit_attempted && !p->detaching)p->fatal=-ESTALE;}
static void description(void *data,struct wl_output *output,const char *text){(void)data;(void)output;(void)text;}
static const struct wl_output_listener output_listener={geometry,mode,output_done,scale,output_name,description};
static void format(void *data,struct zwp_linux_dmabuf_v1 *object,uint32_t fmt){(void)data;(void)object;(void)fmt;}
static void modifier(void *data,struct zwp_linux_dmabuf_v1 *object,uint32_t fmt,uint32_t hi,uint32_t lo)
{struct client *p=data;(void)object;if(fmt==LV_XRGB && !hi && !lo)p->g.linear_xrgb=1;}
static const struct zwp_linux_dmabuf_v1_listener dmabuf_listener={format,modifier};
static void clock_id(void *data,struct wp_presentation *object,uint32_t id){struct client *p=data;(void)object;p->g.clock_seen=1;p->g.clock_id=id;}
static const struct wp_presentation_listener presentation_listener={clock_id};
static void global(void *data,struct wl_registry *registry,uint32_t name,const char *interface,uint32_t version)
{
 struct client *p=data;unsigned at;uint32_t minimum;
 if(!strcmp(interface,"wl_seat")){if(p->seat_name)p->fatal=-ENOTSUP;else {p->seat_name=name;p->g.seats=1;}return;}
 if(!strcmp(interface,"wl_compositor")){at=0;minimum=4;}
 else if(!strcmp(interface,"wl_output")){at=1;minimum=4;++p->g.outputs;}
 else if(!strcmp(interface,"xdg_wm_base")){at=2;minimum=1;}
 else if(!strcmp(interface,"zwp_linux_dmabuf_v1")){at=3;minimum=3;}
 else if(!strcmp(interface,"wp_presentation")){at=4;minimum=1;}else return;
 if(version<minimum || p->names[at]){p->fatal=-ENOTSUP;return;}
 p->names[at]=name;
 switch(at){
 case 0:p->compositor=wl_registry_bind(registry,name,&wl_compositor_interface,minimum);if(!p->compositor)p->fatal=-ENOMEM;break;
 case 1:p->output=wl_registry_bind(registry,name,&wl_output_interface,minimum);if(!p->output || wl_output_add_listener(p->output,&output_listener,p))p->fatal=-ENOMEM;break;
 case 2:p->wm=wl_registry_bind(registry,name,&xdg_wm_base_interface,minimum);if(!p->wm || xdg_wm_base_add_listener(p->wm,&wm_listener,p))p->fatal=-ENOMEM;break;
 case 3:p->dmabuf=wl_registry_bind(registry,name,&zwp_linux_dmabuf_v1_interface,minimum);if(!p->dmabuf || zwp_linux_dmabuf_v1_add_listener(p->dmabuf,&dmabuf_listener,p))p->fatal=-ENOMEM;break;
 default:p->presentation=wl_registry_bind(registry,name,&wp_presentation_interface,minimum);if(!p->presentation || wp_presentation_add_listener(p->presentation,&presentation_listener,p))p->fatal=-ENOMEM;break;
 }
 if(!p->fatal)p->g.globals|=1u<<at;
}
static void removed(void *data,struct wl_registry *registry,uint32_t name)
{struct client *p=data;(void)registry;if(name==p->seat_name){p->g.seats=0;p->fatal=-ENODEV;}for(unsigned i=0;i<5;++i)if(p->names[i]==name){p->g.globals&=~(1u<<i);if(i==1)p->g.outputs=0;p->fatal=-ENODEV;}}
static const struct wl_registry_listener registry_listener={global,removed};
static void configure(void *data,struct xdg_toplevel *top,int32_t width,int32_t height,struct wl_array *states)
{
 struct client *p=data;(void)top;p->pending_width=(uint32_t)width;p->pending_height=(uint32_t)height;p->pending_fullscreen=0;
 if(states->size%sizeof(uint32_t)){p->fatal=-EPROTO;return;}
 for(size_t at=0;at<states->size;at+=sizeof(uint32_t)){uint32_t state;memcpy(&state,(const uint8_t *)states->data+at,sizeof(state));
  if(state==XDG_TOPLEVEL_STATE_FULLSCREEN)p->pending_fullscreen=1;}
}
static void close_view(void *data,struct xdg_toplevel *top){struct client *p=data;(void)top;p->fatal=-ECANCELED;}
static const struct xdg_toplevel_listener top_listener={.configure=configure,.close=close_view};
static void surface_configure(void *data,struct xdg_surface *surface,uint32_t serial)
{struct client *p=data;xdg_surface_ack_configure(surface,serial);p->g.config_width=p->pending_width;p->g.config_height=p->pending_height;p->g.fullscreen=p->pending_fullscreen;p->g.configured=1;if(p->lease.commit_attempted && !p->detaching && lv_preflight(&p->g))p->fatal=-ESTALE;}
static const struct xdg_surface_listener xdg_listener={surface_configure};
static void buffer_release(void *data,struct wl_buffer *buffer)
{struct client *p=data;(void)buffer;stamp_event(p,&p->release_event_ns);++p->buffer_releases;p->lease.buffer_released=1;if(p->buffer_releases>1)p->fatal=-EPROTO;}
static const struct wl_buffer_listener buffer_listener={buffer_release};
static void created(void *data,struct zwp_linux_buffer_params_v1 *params,struct wl_buffer *buffer)
{struct client *p=data;if(p->buffer){p->fatal=-EPROTO;return;}p->buffer=buffer;p->params_done=1;if(wl_buffer_add_listener(buffer,&buffer_listener,p))p->fatal=-ENOMEM;
 if(p->params==params)p->params=NULL;
 zwp_linux_buffer_params_v1_destroy(params);}
static void failed(void *data,struct zwp_linux_buffer_params_v1 *params)
{struct client *p=data;p->params_done=p->params_failed=1;if(p->params==params)p->params=NULL;
 zwp_linux_buffer_params_v1_destroy(params);}
static const struct zwp_linux_buffer_params_v1_listener params_listener={created,failed};
static void sync_output(void *data,struct wp_presentation_feedback *feedback,struct wl_output *output)
{struct client *p=data;(void)feedback;if(output!=p->output)p->fatal=-EXDEV;else ++p->sync_outputs;}
static void presented(void *data,struct wp_presentation_feedback *feedback,uint32_t hi,uint32_t lo,uint32_t ns,uint32_t refresh,uint32_t shi,uint32_t slo,uint32_t kind)
{
 struct client *p=data;uint64_t sec=((uint64_t)hi<<32)|lo;stamp_event(p,&p->presented_event_ns);
 if(ns>=1000000000u || sec>(UINT64_MAX-ns)/1000000000u)p->fatal=-EOVERFLOW;
 else p->timestamp_ns=sec*1000000000u+ns;
 ++p->presented;p->kind=kind;p->refresh_ns=refresh;p->sequence=((uint64_t)shi<<32)|slo;
 if(p->feedback==feedback)p->feedback=NULL;
 wp_presentation_feedback_destroy(feedback);
}
static void discarded(void *data,struct wp_presentation_feedback *feedback)
{struct client *p=data;++p->discarded;p->fatal=-EIO;if(p->feedback==feedback)p->feedback=NULL;
 wp_presentation_feedback_destroy(feedback);}
static const struct wp_presentation_feedback_listener feedback_listener={sync_output,presented,discarded};
static int connect_parent(struct client *p)
{
 const char *path="/run/user/1000/wayland-lumenos";struct sockaddr_un address={.sun_family=AF_UNIX};struct stat st;struct ucred cred;socklen_t size=sizeof(cred);int fd;
 if(getuid()!=1000u || geteuid()!=1000u)return -EPERM;
 if(lstat("/run/user/1000",&st) || !S_ISDIR(st.st_mode) || st.st_uid!=1000u || (st.st_mode&(S_IWGRP|S_IWOTH)))return -EPERM;
 if(lstat(path,&st) || !S_ISSOCK(st.st_mode) || st.st_uid!=1000u)return -ENODEV;
 if(strlen(path)>=sizeof(address.sun_path))return -EINVAL;
 memcpy(address.sun_path,path,strlen(path)+1u);
 fd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0);if(fd<0)return -errno;
 /* One nonblocking connection attempt. Backlog/in-progress errors decline;
  * there is no retry/reconnect to a possibly different compositor. */
 if(connect(fd,(struct sockaddr *)&address,(socklen_t)sizeof(address)) || getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&cred,&size) ||
    size!=sizeof(cred) || cred.uid!=1000u || cred.pid!=(pid_t)LV_PARENT_PID){(void)close(fd);return -ENOTCONN;}
 p->g.peer_uid=cred.uid;p->g.peer_pid=(uint32_t)cred.pid;
 p->display=wl_display_connect_to_fd(fd);if(!p->display)return -EIO; /* API owns/closes fd even on failure. */
 p->registry=wl_display_get_registry(p->display);if(!p->registry || wl_registry_add_listener(p->registry,&registry_listener,p))return -ENOMEM;
 return 0;
}
static int make_role(struct client *p)
{
 p->surface=wl_compositor_create_surface(p->compositor);if(!p->surface)return -ENOMEM;
 p->xdg=xdg_wm_base_get_xdg_surface(p->wm,p->surface);if(!p->xdg || xdg_surface_add_listener(p->xdg,&xdg_listener,p))return -ENOMEM;
 p->top=xdg_surface_get_toplevel(p->xdg);if(!p->top || xdg_toplevel_add_listener(p->top,&top_listener,p))return -ENOMEM;
 xdg_toplevel_set_title(p->top,"LumenOS frame test");xdg_toplevel_set_app_id(p->top,"lumenos-gc520-visible");
 xdg_toplevel_set_fullscreen(p->top,p->output);wl_surface_commit(p->surface);return 0;
}
static int present_once(struct client *p,struct lx_context *c,struct lx_result *r)
{
 struct wl_region *opaque;uint64_t end;int e;
 e=connect_parent(p);if(e)return e;
 e=synchronize(p,0);if(e)return e;e=synchronize(p,0);if(e)return e;
 if(p->g.globals!=31 || p->g.outputs!=1 || !p->compositor || !p->output || !p->wm || !p->dmabuf || !p->presentation)return -ENOTSUP;
 e=make_role(p);if(e)return e;e=deadline(&end,2000000000ull);if(e)return e;e=pump(p,end,&p->g.configured,0);if(e)return e;
 e=lv_preflight(&p->g);if(e)return e;
 p->render_attempted=1;e=lv_render_held(c,r);if(e)return e;p->lease.render_held=1;
 e=lv_render_valid(r);if(e)return e;
 e=synchronize(p,0);if(e)return e;e=lv_preflight(&p->g);if(e)return e;
 p->params=zwp_linux_dmabuf_v1_create_params(p->dmabuf);if(!p->params || zwp_linux_buffer_params_v1_add_listener(p->params,&params_listener,p))return -ENOMEM;
 zwp_linux_buffer_params_v1_add(p->params,c->target.export_fd,0,64,7680,0,0);
 zwp_linux_buffer_params_v1_create(p->params,1920,1080,LV_XRGB,0);
 e=deadline(&end,2000000000ull);if(e)return e;e=pump(p,end,&p->params_done,0);if(e)return e;
 if(p->params_failed || !p->buffer)return -ENOTSUP;
 e=lv_preflight(&p->g);if(e)return e;
 opaque=wl_compositor_create_region(p->compositor);if(!opaque)return -ENOMEM;
 wl_region_add(opaque,0,0,1080,1920);wl_surface_set_opaque_region(p->surface,opaque);wl_region_destroy(opaque);
 xdg_surface_set_window_geometry(p->xdg,0,0,1080,1920);wl_surface_set_buffer_scale(p->surface,1);
 wl_surface_set_buffer_transform(p->surface,WL_OUTPUT_TRANSFORM_90);
 p->feedback=wp_presentation_feedback(p->presentation,p->surface);if(!p->feedback || wp_presentation_feedback_add_listener(p->feedback,&feedback_listener,p))return -ENOMEM;
 p->commit_g=p->g;p->lease.commit_attempted=1; /* Mark BEFORE possible wire submission. */
 wl_surface_attach(p->surface,p->buffer,0,0);wl_surface_damage_buffer(p->surface,0,0,1920,1080);wl_surface_commit(p->surface);
 e=deadline(&end,3000000000ull);if(e)return e;e=pump(p,end,&p->presented,0);if(e)return e;
 if(p->presented!=1 || p->discarded || p->sync_outputs!=1 || !p->timestamp_ns || (p->kind&7u)!=7u || p->refresh_ns<16000000u || p->refresh_ns>17000000u)return -ENOTSUP;
 e=deadline(&end,8000000000ull);if(e)return e;e=pump(p,end,NULL,0);if(!e)p->hold_complete=1;return e;
}
static int detach(struct client *p)
{
 uint64_t end;int e;p->detaching=1;
 if(p->lease.commit_attempted){
  e=now(&p->detach_request_ns);if(e)return e;
  wl_surface_attach(p->surface,NULL,0,0);wl_surface_commit(p->surface);
  e=synchronize(p,1);if(e)return e;p->lease.detach_acknowledged=1;p->detach_ack_ns=p->sync_event_ns;
 }
 /* Role/surface removal MUST precede release wait. Weston can retain its GL
  * surface busy reference until surface destruction; kiosk successor mapping
  * also runs on role removal. Keep wl_buffer and ALL storage/producer refs. */
 e=now(&p->role_request_begin_ns);if(e)return e;
 if(p->top){xdg_toplevel_destroy(p->top);p->top=NULL;}
 if(p->xdg){xdg_surface_destroy(p->xdg);p->xdg=NULL;}
 if(p->surface){wl_surface_destroy(p->surface);p->surface=NULL;}
 p->roles_destroyed=1;
 e=now(&p->role_request_end_ns);if(e)return e;
 e=synchronize(p,1);if(e)return e;p->lease.role_removed_acknowledged=1;p->role_ack_ns=p->sync_event_ns;
 if(p->lease.commit_attempted && !p->lease.buffer_released){
  e=deadline(&end,2000000000ull);if(e)return e;
  /* A live wl_buffer object remains to receive the real release event. */
  e=pump(p,end,&p->buffer_releases,1);if(e)return e;
 }
 if(p->buffer){wl_buffer_destroy(p->buffer);p->buffer=NULL;}
 e=synchronize(p,1);if(!e){p->restored_sync=1;p->final_sync_ack_ns=p->sync_event_ns;}return e;
}

static void string(GString *s,const char *text)
{
 g_string_append_c(s,'"');for(const unsigned char *p=(const unsigned char *)text;*p;++p){if(*p=='"' || *p=='\\')g_string_append_c(s,'\\');
 if(*p<32 || *p>=127)g_string_append_printf(s,"\\u%04x",(unsigned)*p);else g_string_append_c(s,(char)*p);}g_string_append_c(s,'"');
}
static int report(struct client *p,const struct lx_context *c,const struct lx_result *r,const struct ld_gst *producer,int error,int uncertain)
{
 GString *s=g_string_new(NULL);int e;if(!s)return -1;
 g_string_append_printf(s,"{\"registry_mask\":%u,\"outputs\":%u,\"seats\":%u,\"clock_id\":%u,\"linear_xrgb\":%s,\"case\":%u,\"state\":%d,\"error\":%d,\"cleanup_error\":%d,\"peer_pid\":%u,\"peer_uid\":%u,"
 "\"render_attempted\":%s,\"render_state\":%d,\"render_stage\":%u,\"render_error\":%d,\"render_cleanup_error\":%d,"
 "\"submit_attempts\":%u,\"fence_checked\":%s,\"fence_status\":%d,\"pixel_match\":%s,\"source_unchanged\":%s,"
 "\"source_crc32\":%u,\"target_crc32\":%u,\"bytes_compared\":%u,\"target_mismatches\":%u,\"target_guard_mismatches\":%u,"
 "\"source_imports\":%u,\"target_imports\":%u,\"packet_words\":%u,\"bands\":%u,"
 "\"commit_attempted\":%s,\"buffer_accepted\":%s,\"params_failed\":%s,\"buffer_releases\":%u,\"detach_acknowledged\":%s,"
 "\"roles_destroyed\":%s,\"role_removed_acknowledged\":%s,\"restored_sync\":%s,\"hold_complete\":%s,\"presented\":%u,\"discarded\":%u,\"sync_outputs\":%u,\"kind\":%u,"
 "\"zero_copy\":%s,\"presentation_timestamp_ns\":%"PRIu64",\"refresh_ns\":%u,\"sequence\":%"PRIu64","
 "\"commit_geometry\":{\"width\":%u,\"height\":%u,\"scale\":%u,\"transform\":%u,\"config_width\":%u,\"config_height\":%u},"
 "\"producer_released\":%s,\"producer_stop_error\":%d,\"producer_read_start\":%u,\"producer_read_end\":%u,\"producer_readbacks\":%u,"
 "\"GPU_cleanup_called\":%s,\"source_release_called\":%s,",
 p->g.globals,p->g.outputs,p->g.seats,p->g.clock_id,p->g.linear_xrgb?"true":"false",LV_CASE,uncertain?9:error?8:7,error,p->cleanup_error,p->g.peer_pid,p->g.peer_uid,p->render_attempted?"true":"false",r->state,r->stage,r->error,r->cleanup_error,
 r->submit_attempts,r->fence_checked?"true":"false",r->fence_status,r->pixel_match?"true":"false",r->source_unchanged?"true":"false",r->source_crc,r->owner.view[0].crc32,
 r->bytes_compared,r->owner.view[0].mismatches,r->owner.view[0].guard_mismatches,r->source_imports,r->target_imports,r->packet_words,r->bands,
 p->lease.commit_attempted?"true":"false",p->params_done && !p->params_failed?"true":"false",p->params_failed?"true":"false",p->buffer_releases,
 p->lease.detach_acknowledged?"true":"false",p->roles_destroyed?"true":"false",p->lease.role_removed_acknowledged?"true":"false",p->restored_sync?"true":"false",p->hold_complete?"true":"false",p->presented,p->discarded,p->sync_outputs,p->kind,
 (p->kind&8u)?"true":"false",p->timestamp_ns,p->refresh_ns,p->sequence,p->commit_g.width,p->commit_g.height,p->commit_g.scale,p->commit_g.transform,p->commit_g.config_width,p->commit_g.config_height,
 producer->released?"true":"false",producer->stop_error,producer->read_start,producer->read_end,producer->readbacks,c->target.gpu.cleanup_called?"true":"false",c->release_called?"true":"false");
 g_string_append_printf(s,"\"client_receive_timing\":{\"clock_id\":1,\"event_clock_error\":%d,"
 "\"presented_event_ns\":%"PRIu64",\"detach_request_ns\":%"PRIu64",\"detach_ack_ns\":%"PRIu64","
 "\"role_request_begin_ns\":%"PRIu64",\"role_request_end_ns\":%"PRIu64",\"role_ack_ns\":%"PRIu64","
 "\"release_event_ns\":%"PRIu64",\"final_sync_ack_ns\":%"PRIu64"},\"replacement_presentation_observed\":false,",
 p->event_clock_error,p->presented_event_ns,p->detach_request_ns,p->detach_ack_ns,p->role_request_begin_ns,p->role_request_end_ns,p->role_ack_ns,p->release_event_ns,p->final_sync_ack_ns);
 g_string_append_printf(s,"\"profile\":{\"core\":%u,\"model\":%"PRIu64",\"revision\":%"PRIu64",\"product\":%"PRIu64",\"customer\":%"PRIu64",\"eco\":%"PRIu64",\"features\":[",
 r->owner.identity.core,r->owner.identity.model,r->owner.identity.revision,r->owner.identity.product,r->owner.identity.customer,r->owner.identity.eco);
 for(unsigned i=0;i<13;++i)g_string_append_printf(s,"%s%u",i?",":"",r->owner.identity.features[i]);
 g_string_append(s,"]},\"producer_input_sha256\":");string(s,producer->input_sha256);g_string_append(s,",\"decoded_sha256\":");string(s,producer->decoded_sha256);g_string_append(s,",\"producer_message\":");string(s,producer->error_message);
 g_string_append_printf(s,",\"framebuffer_control_by_client\":false,\"service_or_master_control_by_client\":false,\"panel60_qualified\":false,"
 "\"observer_confirmation_required\":true,\"software_restored_pending_observer\":%s}\n",(!error && !uncertain)?"true":"false");
 e=fputs(s->str,stdout)==EOF || fflush(stdout);g_string_free(s,TRUE);return e?-1:0;
}
int main(int argc,char **argv)
{
 struct client *p;struct lx_context *c;struct lx_result *r;struct ld_gst *producer;struct ld_producer api;
 uint8_t *before,*after,*expected;struct sigaction action={0};int e,uncertain=0;
 if(argc!=7 || strcmp(argv[1],"--device") || strcmp(argv[2],"/dev/dri/renderD128") || strcmp(argv[3],"--case") ||
    strcmp(argv[4],"native-visible-once") || strcmp(argv[5],"--timeout-ms") || strcmp(argv[6],"500"))return 2;
 action.sa_handler=stop_signal;sigemptyset(&action.sa_mask);
 if(sigaction(SIGTERM,&action,NULL) || sigaction(SIGINT,&action,NULL))return 2;
 action.sa_handler=SIG_IGN;if(sigaction(SIGPIPE,&action,NULL))return 2;
 p=calloc(1,sizeof(*p));c=malloc(sizeof(*c));r=calloc(1,sizeof(*r));producer=malloc(sizeof(*producer));
 before=malloc(LD_PACKED_BYTES);after=malloc(LD_PACKED_BYTES);expected=malloc(LM_TARGET_BYTES);
 if(!p || !c || !r || !producer || !before || !after || !expected){free(p);free(c);free(r);free(producer);free(before);free(after);free(expected);return 2;}
 ld_gst_init(producer,&api);api.release=lx_gst_release;lx_init(c,ld_linux_ops(),lm_linux_owner(),&api,before,after,expected);
 e=present_once(p,c,r);
 if(c->target.gpu.state==LT_QUARANTINED || c->target.gpu.state==LT_ATTEMPTED || c->target.gpu.state==LT_INFLIGHT)uncertain=1;
 if(!uncertain && p->display){int cleanup=detach(p);if(cleanup){p->cleanup_error=cleanup;if(!e)e=cleanup;}}
 if(p->lease.render_held){
  if(!lv_release_allowed(&p->lease))uncertain=1;
  else if(!uncertain){int cleanup=lx_cleanup(c);if(cleanup && !p->cleanup_error)p->cleanup_error=cleanup;if(!e && cleanup)e=cleanup;}
 }
 if(!e && (p->fatal || !p->hold_complete || !p->roles_destroyed || !p->lease.role_removed_acknowledged || !p->restored_sync || p->buffer_releases!=1 || p->presented!=1 || p->discarded ||
    !producer->released || producer->stop_error || producer->sync_error || producer->unmap_error || producer->read_start!=2 || producer->read_end!=2 || producer->readbacks!=2))e=-EPROTO;
 if(report(p,c,r,producer,e,uncertain)){fputs("Result output failed; stop.\n",stderr);e=-EIO;}
 if(uncertain || producer->stop_error){fputs("Resources/graph retained until process exit; no retry/reuse/reset.\n",stderr);return uncertain?3:1;}
 if(p->display)wl_display_disconnect(p->display);
 free(p);free(c);free(r);free(producer);free(before);free(after);free(expected);return e?1:0;
}
