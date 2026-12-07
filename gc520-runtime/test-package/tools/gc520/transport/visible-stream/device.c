/* SPDX-License-Identifier: MIT */
/* Device client: compile/link only on the build host. */
int vp_single_frame_unused(int,char **);
#define main vp_single_frame_unused
#include "../visible/client.c"
#undef main
#include "provider.h"
#include "predictions.h"
struct vp_client;
struct vp_buffer {struct vp_client *owner;uint32_t slot;struct wl_buffer *proxy;uint32_t free,last_index,releases;};
struct vp_feedback {
 struct vp_client *owner;uint32_t index;struct wp_presentation_feedback *proxy;
 uint32_t done,presented,discarded,sync_outputs,kind,refresh_ns;
 uint64_t timestamp_ns,sequence,receive_ns,release_ns,commit_ns,flush_ns;
};
struct vp_memory {uint64_t timestamp_ns,cma_total_kb,cma_free_kb,available_kb;int valid;};
struct vp_client {
 struct client b;struct vr_context *ring;struct vp_gst *producer;
 struct vp_buffer buffers[VR_SLOTS];struct vp_feedback frames[VR_COUNT];
 uint32_t params_done,params_failed,creating,presented_total,commit_attempts;
 uint64_t begin_ns,end_ns;int buffer_objects_destroyed;struct vp_memory memory[3];
};
/* Fixed read-only proc metadata, bounded lines. Context, not release proof. */
static int vp_memory_read(struct vp_memory *m)
{
 FILE *file;char line[128],key[64],unit[16];uint64_t value;unsigned lines=0,seen=0;int e=now(&m->timestamp_ns);
 if(e)return e;
 file=fopen("/proc/meminfo","re");if(!file)return -errno;
 while(fgets(line,sizeof(line),file)){
  if(++lines>512u){(void)fclose(file);return -EOVERFLOW;}
  if(sscanf(line,"%63s %"SCNu64" %15s",key,&value,unit)!=3 || strcmp(unit,"kB"))continue;
  if(!strcmp(key,"CmaTotal:")){m->cma_total_kb=value;seen|=1u;}
  if(!strcmp(key,"CmaFree:")){m->cma_free_kb=value;seen|=2u;}
  if(!strcmp(key,"MemAvailable:")){m->available_kb=value;seen|=4u;}
 }
 e=ferror(file)?-EIO:0;if(fclose(file) && !e)e=-EIO;if(e)return e;
 if(seen!=7 || !m->cma_total_kb || m->cma_free_kb>m->cma_total_kb)return -EPROTO;
 m->valid=1;return 0;
}
static void vp_buffer_release(void *user,struct wl_buffer *proxy)
{
 struct vp_buffer *slot=user;struct vp_client *v=slot->owner;uint64_t stamp=0;int e;
 if(slot->proxy!=proxy || slot->last_index>=VR_COUNT){v->b.fatal=-EPROTO;return;}
 e=now(&stamp);if(e){v->b.fatal=e;v->b.event_clock_error=e;}
 if(vr_release(v->ring,slot->slot,slot->last_index+1u)){v->b.fatal=-EPROTO;return;}
 ++slot->releases;slot->free=1;v->frames[slot->last_index].release_ns=stamp;
}
static const struct wl_buffer_listener vp_buffer_listener={vp_buffer_release};
static void vp_created(void *user,struct zwp_linux_buffer_params_v1 *params,struct wl_buffer *buffer)
{
 struct vp_client *v=user;struct vp_buffer *slot=&v->buffers[v->creating];
 if(slot->proxy){v->b.fatal=-EPROTO;return;}slot->proxy=buffer;v->params_done=1;
 if(wl_buffer_add_listener(buffer,&vp_buffer_listener,slot))v->b.fatal=-ENOMEM;
 if(v->b.params==params)v->b.params=NULL;
 zwp_linux_buffer_params_v1_destroy(params);
}
static void vp_failed(void *user,struct zwp_linux_buffer_params_v1 *params)
{struct vp_client *v=user;v->params_done=v->params_failed=1;if(v->b.params==params)v->b.params=NULL;
 zwp_linux_buffer_params_v1_destroy(params);}
static const struct zwp_linux_buffer_params_v1_listener vp_params_listener={vp_created,vp_failed};
static void vp_sync_output(void *user,struct wp_presentation_feedback *proxy,struct wl_output *output)
{struct vp_feedback *f=user;(void)proxy;if(output!=f->owner->b.output)f->owner->b.fatal=-EXDEV;else ++f->sync_outputs;}
static void vp_presented(void *user,struct wp_presentation_feedback *proxy,uint32_t hi,uint32_t lo,uint32_t ns,uint32_t refresh,uint32_t shi,uint32_t slo,uint32_t kind)
{
 struct vp_feedback *f=user;struct vp_client *v=f->owner;uint64_t sec=((uint64_t)hi<<32)|lo;int e=now(&f->receive_ns);
 if(e){v->b.fatal=e;v->b.event_clock_error=e;}
 if(f->proxy!=proxy || f->done || ns>=1000000000u || sec>(UINT64_MAX-ns)/1000000000u)v->b.fatal=-EPROTO;
 else {f->timestamp_ns=sec*1000000000u+ns;f->sequence=((uint64_t)shi<<32)|slo;f->kind=kind;f->refresh_ns=refresh;f->presented=1;++v->presented_total;}
 f->done=1;f->proxy=NULL;wp_presentation_feedback_destroy(proxy);
}
static void vp_discarded(void *user,struct wp_presentation_feedback *proxy)
{struct vp_feedback *f=user;f->discarded=f->done=1;f->owner->b.fatal=-EIO;f->proxy=NULL;wp_presentation_feedback_destroy(proxy);}
static const struct wp_presentation_feedback_listener vp_feedback_listener={vp_sync_output,vp_presented,vp_discarded};
static int vp_make_buffers(struct vp_client *v)
{
 for(uint32_t i=0;i<VR_SLOTS;++i){struct client *b=&v->b;uint64_t end;int e;
  v->buffers[i]=(struct vp_buffer){v,i,NULL,1,UINT32_MAX,0};v->creating=i;v->params_done=v->params_failed=0;
  b->params=zwp_linux_dmabuf_v1_create_params(b->dmabuf);
  if(!b->params || zwp_linux_buffer_params_v1_add_listener(b->params,&vp_params_listener,v))return -ENOMEM;
  zwp_linux_buffer_params_v1_add(b->params,v->ring->slots[i].owner.export_fd,0,64,7680,0,0);
  zwp_linux_buffer_params_v1_create(b->params,1920,1080,LV_XRGB,0);
  e=deadline(&end,2000000000ull);if(!e)e=pump(b,end,&v->params_done,0);if(e)return e;
  if(v->params_failed || !v->buffers[i].proxy)return -ENOTSUP;
 }
 return 0;
}
static int vp_wait_frame(struct vp_client *v,uint32_t i)
{
 struct vp_feedback *f=&v->frames[i];uint64_t end;int e=deadline(&end,2000000000ull);
 if(!e)e=pump(&v->b,end,&f->done,0);
 if(e)return e;
 if(f->presented!=1 || f->discarded || f->sync_outputs!=1 || f->kind!=15 ||
  f->refresh_ns<16000000u || f->refresh_ns>17000000u || !f->timestamp_ns)return -ENOTSUP;
 return 0;
}
static int vp_run(struct vp_client *v)
{
 struct client *b=&v->b;struct wl_region *opaque;uint64_t end;int e;
 e=connect_parent(b);if(e)return e;e=synchronize(b,0);if(e)return e;e=synchronize(b,0);if(e)return e;
 if(b->g.globals!=31 || b->g.outputs!=1 || !b->compositor || !b->output || !b->wm || !b->dmabuf || !b->presentation)return -ENOTSUP;
 e=make_role(b);if(e)return e;e=deadline(&end,2000000000ull);if(!e)e=pump(b,end,&b->g.configured,0);if(e)return e;
 e=lv_preflight(&b->g);if(e)return e;e=vp_memory_read(&v->memory[0]);if(e)return e;e=vr_setup(v->ring);if(e)return e;
 e=vp_make_buffers(v);if(e)return e;
 opaque=wl_compositor_create_region(b->compositor);if(!opaque)return -ENOMEM;
 wl_region_add(opaque,0,0,1080,1920);wl_surface_set_opaque_region(b->surface,opaque);wl_region_destroy(opaque);
 xdg_surface_set_window_geometry(b->xdg,0,0,1080,1920);wl_surface_set_buffer_scale(b->surface,1);wl_surface_set_buffer_transform(b->surface,WL_OUTPUT_TRANSFORM_90);
 e=now(&v->begin_ns);if(e)return e;
 for(uint32_t i=0;i<VR_COUNT;++i){struct vp_feedback *f=&v->frames[i];uint32_t slot=i%VR_SLOTS;
  /* This imports/computes metadata while the destination may still be held.
   * Correctness-only full CPU diagnostics are NOT a cadence fast path. */
  e=vr_prefetch(v->ring,slot,i);if(e)return e;
  if(i==10u){e=vp_memory_read(&v->memory[1]);if(e)return e;}
  if(i){e=vp_wait_frame(v,i-1u);if(e)return e;}
  e=deadline(&end,2000000000ull);if(!e)e=pump(b,end,&v->buffers[slot].free,0);if(e)return e;
  e=vr_draw(v->ring,slot);if(e)return e;e=lv_preflight(&b->g);if(e)return e;
  *f=(struct vp_feedback){.owner=v,.index=i};f->proxy=wp_presentation_feedback(b->presentation,b->surface);
  if(!f->proxy || wp_presentation_feedback_add_listener(f->proxy,&vp_feedback_listener,f))return -ENOMEM;
  e=vr_commit(v->ring,slot);if(e)return e;
  b->commit_g=b->g;b->lease.commit_attempted=1;v->buffers[slot].free=0;v->buffers[slot].last_index=i;++v->commit_attempts;
  e=now(&f->commit_ns);if(e)return e;
  wl_surface_attach(b->surface,v->buffers[slot].proxy,0,0);wl_surface_damage_buffer(b->surface,0,0,1920,1080);wl_surface_commit(b->surface);
  /* Flush before prefetch so CPU diagnostic work cannot retain a commit in
   * the client queue. Backpressure is a STOP, never an unbounded flush retry. */
  if(wl_display_flush(b->display)<0)return errno?-errno:-EIO;
  e=now(&f->flush_ns);if(e)return e;
 }
 e=vp_wait_frame(v,VR_COUNT-1u);if(e)return e;
 e=deadline(&end,1000000000ull);if(!e)e=pump(b,end,NULL,0);if(e)return e;
 return now(&v->end_ns);
}
static int vp_detach(struct vp_client *v)
{
 struct client *b=&v->b;uint64_t end;int e;b->detaching=1;
 if(b->lease.commit_attempted){
  e=now(&b->detach_request_ns);if(e)return e;wl_surface_attach(b->surface,NULL,0,0);wl_surface_commit(b->surface);
  e=synchronize(b,1);if(e)return e;b->lease.detach_acknowledged=1;b->detach_ack_ns=b->sync_event_ns;
 }
 e=now(&b->role_request_begin_ns);if(e)return e;
 if(b->top){xdg_toplevel_destroy(b->top);b->top=NULL;}if(b->xdg){xdg_surface_destroy(b->xdg);b->xdg=NULL;}if(b->surface){wl_surface_destroy(b->surface);b->surface=NULL;}
 b->roles_destroyed=1;e=now(&b->role_request_end_ns);if(e)return e;e=synchronize(b,1);if(e)return e;
 b->lease.role_removed_acknowledged=1;b->role_ack_ns=b->sync_event_ns;
 for(uint32_t i=0;i<VR_SLOTS;++i)if(v->ring->slots[i].phase==VR_CONSUMER){
  e=deadline(&end,2000000000ull);if(!e)e=pump(b,end,&v->buffers[i].free,1);if(e)return e;
 }
 for(uint32_t i=0;i<VR_SLOTS;++i)if(v->buffers[i].proxy){wl_buffer_destroy(v->buffers[i].proxy);v->buffers[i].proxy=NULL;}
 v->buffer_objects_destroyed=1;e=synchronize(b,1);if(!e){b->restored_sync=1;b->final_sync_ack_ns=b->sync_event_ns;}return e;
}
static int vp_report(struct vp_client *v,int error,int uncertain)
{
 struct vr_context *c=v->ring;struct vp_gst *p=v->producer;GString *s=g_string_new(NULL);int result;
 if(!s)return -ENOMEM;
 g_string_append_printf(s,"{\"case\":589826,\"state\":%d,\"error\":%d,\"cleanup_error\":%d,\"count\":33,\"submissions\":%u,\"source_imports\":%u,\"source_releases\":%u,\"commits\":%u,\"presented\":%u,\"setup_complete\":%s,\"private_cleanup_called\":%s,\"roles_destroyed\":%s,\"role_removed_acknowledged\":%s,\"restored_sync\":%s,\"buffer_objects_destroyed\":%s,\"producer_finished\":%s,\"producer_eos\":%s,\"producer_pushed\":%u,\"producer_pulled\":%u,\"producer_released\":%u,\"producer_stop_error\":%d,\"panel60_qualified\":false,\"observer_required\":true,\"replacement_presentation_observed\":false,",
 uncertain?9:error?8:7,error,v->b.cleanup_error,c->submissions,c->source_imports,c->source_releases,v->commit_attempts,v->presented_total,c->setup_complete?"true":"false",c->cleanup_called?"true":"false",v->b.roles_destroyed?"true":"false",v->b.lease.role_removed_acknowledged?"true":"false",v->b.restored_sync?"true":"false",v->buffer_objects_destroyed?"true":"false",p->finished?"true":"false",p->eos?"true":"false",p->pushed,p->pulled,p->released_samples,p->b.stop_error);
 g_string_append_printf(s,"\"event_clock_error\":%d,\"registry_mask\":%u,\"outputs\":%u,\"seats\":%u,\"clock_id\":%u,\"linear_xrgb\":%s,\"peer_pid\":%u,\"peer_uid\":%u,\"render_opens\":%u,\"render_close_calls\":%u,\"producer_release_calls\":%u,\"producer_read_start\":%u,\"producer_read_end\":%u,\"producer_readbacks\":%u,\"producer_sync_error\":%d,\"producer_unmap_error\":%d,\"input_sha256\":",
 v->b.event_clock_error,v->b.g.globals,v->b.g.outputs,v->b.g.seats,v->b.g.clock_id,v->b.g.linear_xrgb?"true":"false",v->b.g.peer_pid,v->b.g.peer_uid,c->render_opens,c->render_close_calls,p->release_calls,p->b.read_start,p->b.read_end,p->b.readbacks,p->b.sync_error,p->b.unmap_error);
 string(s,p->b.input_sha256);g_string_append(s,",\"memory_context\":[");
 for(unsigned i=0;i<3;++i)g_string_append_printf(s,"%s{\"phase\":%u,\"valid\":%s,\"timestamp_ns\":%"PRIu64",\"CmaTotal_kB\":%"PRIu64",\"CmaFree_kB\":%"PRIu64",\"MemAvailable_kB\":%"PRIu64"}",i?",":"",i,v->memory[i].valid?"true":"false",v->memory[i].timestamp_ns,v->memory[i].cma_total_kb,v->memory[i].cma_free_kb,v->memory[i].available_kb);
 g_string_append(s,"],\"frames\":[");
 for(uint32_t i=0;i<VR_COUNT;++i){const struct vr_frame *f=&c->frames[i];const struct vp_feedback *w=&v->frames[i];
  g_string_append_printf(s,"%s{\"index\":%u,\"slot\":%u,\"generation\":%"PRIu64",\"pts_ns\":%"PRIu64",\"stage\":%u,\"fence_status\":%d,\"pixel_match\":%s,\"source_unchanged\":%s,\"source_crc32\":%u,\"target_crc32\":%u,\"mismatches\":%u,\"guards\":%u,\"source_device\":%"PRIu64",\"source_inode\":%"PRIu64",\"source_ready_ns\":%"PRIu64",\"submit_ns\":%"PRIu64",\"fence_ns\":%"PRIu64",\"owner_read_begin_ns\":%"PRIu64",\"owner_read_end_ns\":%"PRIu64",\"compare_end_ns\":%"PRIu64",\"source_snapshot_end_ns\":%"PRIu64",\"source_retired_ns\":%"PRIu64",\"commit_ns\":%"PRIu64",\"flush_ns\":%"PRIu64",\"presentation_ns\":%"PRIu64",\"sequence\":%"PRIu64",\"kind\":%u,\"refresh_ns\":%u,\"presented\":%u,\"discarded\":%u,\"release_receive_ns\":%"PRIu64"}",
 i?",":"",i,f->slot,f->generation,f->pts,f->stage,f->fence_status,f->pixel_match?"true":"false",f->source_unchanged?"true":"false",f->source_crc,f->target_crc,f->mismatches,f->guard_mismatches,f->source.storage_device,f->source.storage_inode,f->source_ready_ns,f->submit_ns,f->fence_ns,f->owner_read_begin_ns,f->owner_read_end_ns,f->compare_end_ns,f->source_snapshot_end_ns,f->source_retired_ns,w->commit_ns,w->flush_ns,w->timestamp_ns,w->sequence,w->kind,w->refresh_ns,w->presented,w->discarded,w->release_ns);
 }
 g_string_append(s,"],\"slots\":[");
 for(uint32_t i=0;i<VR_SLOTS;++i){const struct vr_slot *slot=&c->slots[i];const struct ld_result *id=&slot->result.identity;
  g_string_append_printf(s,"%s{\"slot\":%u,\"commits\":%u,\"releases\":%u,\"phase\":%d,\"target_device\":%"PRIu64",\"target_inode\":%"PRIu64",\"allocations\":%u,\"mappings\":%u,\"exports\":%u,\"read_start\":%u,\"read_end\":%u,\"core\":%u,\"model\":%"PRIu64",\"revision\":%"PRIu64",\"product\":%"PRIu64",\"customer\":%"PRIu64",\"eco\":%"PRIu64",\"features\":[",
   i?",":"",i,slot->commits,slot->releases,slot->phase,slot->result.storage_device,slot->result.storage_inode,slot->result.owner_allocations,slot->result.owner_mappings,slot->result.prime_exports,slot->result.read_start,slot->result.read_end,id->core,id->model,id->revision,id->product,id->customer,id->eco);
  for(unsigned j=0;j<13;++j)g_string_append_printf(s,"%s%u",j?",":"",id->features[j]);
  g_string_append(s,"]}");
 }

 g_string_append(s,"],\"producer_message\":");string(s,p->b.error_message);g_string_append(s,"}\n");result=fputs(s->str,stdout)==EOF || fflush(stdout);g_string_free(s,TRUE);return result?-EIO:0;
}
#ifndef VP_NO_MAIN
int main(int argc,char **argv)
{
 struct vp_client *v;struct vr_context *c;struct vp_gst *p;struct vr_producer producer;const struct lt_ops *ops;struct lm_owner_ops owner[2];uint8_t *before,*after,*expected,*target_readback;struct sigaction action={0};int e,uncertain=0;
 if(argc!=7 || strcmp(argv[1],"--device") || strcmp(argv[2],"/dev/dri/renderD128") || strcmp(argv[3],"--case") || strcmp(argv[4],"visible-stream-correctness-33") || strcmp(argv[5],"--timeout-ms") || strcmp(argv[6],"500"))return 2;
 action.sa_handler=stop_signal;sigemptyset(&action.sa_mask);if(sigaction(SIGTERM,&action,NULL) || sigaction(SIGINT,&action,NULL))return 2;action.sa_handler=SIG_IGN;if(sigaction(SIGPIPE,&action,NULL))return 2;
 v=calloc(1,sizeof(*v));c=calloc(1,sizeof(*c));p=calloc(1,sizeof(*p));before=malloc(LD_PACKED_BYTES);after=malloc(LD_PACKED_BYTES);expected=malloc(LM_TARGET_BYTES);target_readback=malloc(LM_TARGET_BYTES);
 if(!v || !c || !p || !before || !after || !expected || !target_readback){free(v);free(c);free(p);free(before);free(after);free(expected);free(target_readback);return 2;}
 v->ring=c;v->producer=p;vp_gst_init(p,&producer);ops=ld_linux_ops();for(unsigned i=0;i<2;++i)owner[i]=*lm_linux_owner();vr_init(c,ops,owner,&producer,vp_predictions,before,after,expected,target_readback);
 e=vp_run(v);if(c->quarantined)uncertain=1;
 if(!uncertain && v->b.display){int cleanup=vp_detach(v);if(cleanup){v->b.cleanup_error=cleanup;if(!e)e=cleanup;}}
 for(unsigned i=0;i<2;++i)if(c->slots[i].phase==VR_CONSUMER)uncertain=1;
 if(!uncertain && c->used){int cleanup=vr_cleanup(c);if(cleanup){v->b.cleanup_error=cleanup;if(!e)e=cleanup;}}
 if(!uncertain){int metadata=vp_memory_read(&v->memory[2]);if(metadata && !e)e=metadata;}
 if(!e && (v->b.fatal || v->b.event_clock_error || !v->b.restored_sync || c->failed || !p->finished || !p->eos || p->pushed!=33 || p->pulled!=33 || p->released_samples!=33 || c->submissions!=33 || c->source_imports!=33 || c->source_releases!=33 || v->presented_total!=33))e=-EPROTO;
 if(vp_report(v,e,uncertain))e=-EIO;
 if(uncertain || p->b.stop_error){fputs("Resources/graph retained until process exit; no retry/reset/reuse.\n",stderr);return uncertain?3:1;}
 if(v->b.display)wl_display_disconnect(v->b.display);
 free(v);free(c);free(p);free(before);free(after);free(expected);free(target_readback);return e?1:0;
}
#endif
