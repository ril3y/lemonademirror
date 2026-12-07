/* SPDX-License-Identifier: MIT */
/* Device client: compile/link only on the build host. */
int vt_single_frame_unused(int,char **);
#define main vt_single_frame_unused
#include "../visible/client.c"
#undef main
#include "provider.h"
#include "predictions.h"
struct vt_client;
struct vt_buffer {struct vt_client *owner;uint32_t slot;struct wl_buffer *proxy;uint32_t free,last_index,releases;};
struct vt_feedback {
 struct vt_client *owner;uint32_t index;struct wp_presentation_feedback *proxy;
 uint32_t done,presented,discarded,sync_outputs,kind,refresh_ns;
 uint64_t timestamp_ns,sequence,receive_ns,release_ns,commit_ns,flush_ns;
 uint64_t reused_release_ns,deadline_ns;int64_t enqueue_margin_ns,flush_margin_ns;
};
struct vt_memory {uint64_t timestamp_ns,cma_total_kb,cma_free_kb,available_kb;int valid;};
struct vt_client {
 struct client b;struct vc_context *ring;struct vt_gst *producer;
 struct vt_buffer buffers[VC_SLOTS];struct vt_feedback frames[VC_COUNT];
 uint32_t params_done,params_failed,creating,presented_total,commit_attempts;
 uint64_t begin_ns,end_ns;int buffer_objects_destroyed;struct vt_memory memory[3];
};
/* Fixed read-only proc metadata, bounded lines. Context, not release proof. */
static int vt_memory_read(struct vt_memory *m)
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
static void vt_buffer_release(void *user,struct wl_buffer *proxy)
{
 struct vt_buffer *slot=user;struct vt_client *v=slot->owner;uint64_t stamp=0;int e;
 if(slot->proxy!=proxy || slot->last_index>=VC_COUNT){v->b.fatal=-EPROTO;return;}
 e=now(&stamp);if(e){v->b.fatal=e;v->b.event_clock_error=e;}
 if(vc_release(v->ring,slot->slot,slot->last_index+1u)){v->b.fatal=-EPROTO;return;}
 ++slot->releases;slot->free=1;v->frames[slot->last_index].release_ns=stamp;
}
static const struct wl_buffer_listener vt_buffer_listener={vt_buffer_release};
static void vt_created(void *user,struct zwp_linux_buffer_params_v1 *params,struct wl_buffer *buffer)
{
 struct vt_client *v=user;struct vt_buffer *slot=&v->buffers[v->creating];
 if(slot->proxy){v->b.fatal=-EPROTO;return;}slot->proxy=buffer;v->params_done=1;
 if(wl_buffer_add_listener(buffer,&vt_buffer_listener,slot))v->b.fatal=-ENOMEM;
 if(v->b.params==params)v->b.params=NULL;
 zwp_linux_buffer_params_v1_destroy(params);
}
static void vt_failed(void *user,struct zwp_linux_buffer_params_v1 *params)
{struct vt_client *v=user;v->params_done=v->params_failed=1;if(v->b.params==params)v->b.params=NULL;
 zwp_linux_buffer_params_v1_destroy(params);}
static const struct zwp_linux_buffer_params_v1_listener vt_params_listener={vt_created,vt_failed};
static void vt_sync_output(void *user,struct wp_presentation_feedback *proxy,struct wl_output *output)
{struct vt_feedback *f=user;(void)proxy;if(output!=f->owner->b.output)f->owner->b.fatal=-EXDEV;else ++f->sync_outputs;}
static void vt_presented(void *user,struct wp_presentation_feedback *proxy,uint32_t hi,uint32_t lo,uint32_t ns,uint32_t refresh,uint32_t shi,uint32_t slo,uint32_t kind)
{
 struct vt_feedback *f=user;struct vt_client *v=f->owner;uint64_t sec=((uint64_t)hi<<32)|lo;int e=now(&f->receive_ns);
 if(e){v->b.fatal=e;v->b.event_clock_error=e;}
 if(f->proxy!=proxy || f->done || ns>=1000000000u || sec>(UINT64_MAX-ns)/1000000000u)v->b.fatal=-EPROTO;
 else {f->timestamp_ns=sec*1000000000u+ns;f->sequence=((uint64_t)shi<<32)|slo;f->kind=kind;f->refresh_ns=refresh;f->presented=1;++v->presented_total;}
 f->done=1;f->proxy=NULL;wp_presentation_feedback_destroy(proxy);
}
static void vt_discarded(void *user,struct wp_presentation_feedback *proxy)
{struct vt_feedback *f=user;f->discarded=f->done=1;f->owner->b.fatal=-EIO;f->proxy=NULL;wp_presentation_feedback_destroy(proxy);}
static const struct wp_presentation_feedback_listener vt_feedback_listener={vt_sync_output,vt_presented,vt_discarded};
static int vt_make_buffers(struct vt_client *v)
{
 for(uint32_t i=0;i<VC_SLOTS;++i){struct client *b=&v->b;uint64_t end;int e;
  v->buffers[i]=(struct vt_buffer){v,i,NULL,1,UINT32_MAX,0};v->creating=i;v->params_done=v->params_failed=0;
  b->params=zwp_linux_dmabuf_v1_create_params(b->dmabuf);
  if(!b->params || zwp_linux_buffer_params_v1_add_listener(b->params,&vt_params_listener,v))return -ENOMEM;
  zwp_linux_buffer_params_v1_add(b->params,v->ring->slots[i].owner.export_fd,0,64,7680,0,0);
  zwp_linux_buffer_params_v1_create(b->params,1920,1080,LV_XRGB,0);
  e=deadline(&end,2000000000ull);if(!e)e=pump(b,end,&v->params_done,0);if(e)return e;
  if(v->params_failed || !v->buffers[i].proxy)return -ENOTSUP;
 }
 return 0;
}
static int vt_wait_frame(struct vt_client *v,uint32_t i)
{
 struct vt_feedback *f=&v->frames[i];uint64_t end;int e=deadline(&end,2000000000ull);
 if(!e)e=pump(&v->b,end,&f->done,0);
 if(e)return e;
 if(f->presented!=1 || f->discarded || f->sync_outputs!=1 || f->kind!=15 ||
  f->refresh_ns<16000000u || f->refresh_ns>17000000u || !f->timestamp_ns)return -ENOTSUP;
 return 0;
}
/* Advisory client enqueue/flush margins, NOT server-processing deadlines. */
static int vt_prepare_margin(struct vt_client *v,uint32_t index)
{
 struct vt_feedback *f,*previous;if(index>=VC_COUNT)return -EINVAL;
 f=&v->frames[index];if(!f->commit_ns)return -EPROTO;
 if(!index)return 0;
 previous=&v->frames[index-1u];
 if(previous->presented!=1 || !previous->done || !previous->timestamp_ns)return -EPROTO;
 if(index>=2u){f->reused_release_ns=v->frames[index-2u].release_ns;
  if(!f->reused_release_ns || f->reused_release_ns>f->commit_ns)return -EPROTO;}
 if(previous->refresh_ns<=7000000u || previous->timestamp_ns>UINT64_MAX-previous->refresh_ns)return -EOVERFLOW;
 f->deadline_ns=previous->timestamp_ns+previous->refresh_ns-7000000u;
 if(f->deadline_ns>INT64_MAX || f->commit_ns>INT64_MAX)return -EOVERFLOW;
 f->enqueue_margin_ns=(int64_t)f->deadline_ns-(int64_t)f->commit_ns;return 0;
}
static int vt_finish_margin(struct vt_feedback *f,uint32_t index)
{
 if(f->flush_ns<f->commit_ns)return -EPROTO;
 if(!index)return 0;
 if(!f->deadline_ns || f->flush_ns>INT64_MAX)return -EOVERFLOW;
 f->flush_margin_ns=(int64_t)f->deadline_ns-(int64_t)f->flush_ns;return 0;
}
static int vt_run(struct vt_client *v)
{
 struct client *b=&v->b;struct wl_region *opaque;uint64_t end;int e;
 e=connect_parent(b);if(e)return e;e=synchronize(b,0);if(e)return e;e=synchronize(b,0);if(e)return e;
 if(b->g.globals!=31 || b->g.outputs!=1 || !b->compositor || !b->output || !b->wm || !b->dmabuf || !b->presentation)return -ENOTSUP;
 e=make_role(b);if(e)return e;e=deadline(&end,2000000000ull);if(!e)e=pump(b,end,&b->g.configured,0);if(e)return e;
 e=lv_preflight(&b->g);if(e)return e;e=vt_memory_read(&v->memory[0]);if(e)return e;e=vc_setup(v->ring);if(e)return e;
 e=vt_make_buffers(v);if(e)return e;
 opaque=wl_compositor_create_region(b->compositor);if(!opaque)return -ENOMEM;
 wl_region_add(opaque,0,0,1080,1920);wl_surface_set_opaque_region(b->surface,opaque);wl_region_destroy(opaque);
 xdg_surface_set_window_geometry(b->xdg,0,0,1080,1920);wl_surface_set_buffer_scale(b->surface,1);wl_surface_set_buffer_transform(b->surface,WL_OUTPUT_TRANSFORM_90);
 e=now(&v->begin_ns);if(e)return e;
 for(uint32_t i=0;i<VC_COUNT;++i){struct vt_feedback *f=&v->frames[i];uint32_t slot=i%VC_SLOTS;
  /* Metadata/import/packet prefetch precedes target-release wait.
   * Separate core checks pixels ONLY at endpoints0/332. */
  /* One nonblocking pull attempt at a time while pumping all consumer
   * events between attempts. EAGAIN has no acquired lease; no GPU retry. */
  e=deadline(&end,2000000000ull);if(e)return e;
  for(;;){uint64_t stamp,slice;
   e=vc_prefetch(v->ring,slot,i);if(e!=-EAGAIN || v->ring->failed)break;
   e=now(&stamp);if(e)return e;if(stamp>=end)return -ETIMEDOUT;
   slice=end-stamp>1000000u?stamp+1000000u:end;
   e=pump(b,slice,NULL,0);if(e)return e;
  }
  if(e)return e;
  if(i==10u){e=vt_memory_read(&v->memory[1]);if(e)return e;}
  if(i){e=vt_wait_frame(v,i-1u);if(e)return e;}
  e=deadline(&end,2000000000ull);if(!e)e=pump(b,end,&v->buffers[slot].free,0);if(e)return e;
  e=vc_draw(v->ring,slot);if(e)return e;e=lv_preflight(&b->g);if(e)return e;
  *f=(struct vt_feedback){.owner=v,.index=i};f->proxy=wp_presentation_feedback(b->presentation,b->surface);
  if(!f->proxy || wp_presentation_feedback_add_listener(f->proxy,&vt_feedback_listener,f))return -ENOMEM;
  e=vc_commit(v->ring,slot);if(e)return e;
  b->commit_g=b->g;b->lease.commit_attempted=1;v->buffers[slot].free=0;v->buffers[slot].last_index=i;++v->commit_attempts;
  e=now(&f->commit_ns);if(e)return e;
  e=vt_prepare_margin(v,i);if(e)return e;
  wl_surface_attach(b->surface,v->buffers[slot].proxy,0,0);wl_surface_damage_buffer(b->surface,0,0,1920,1080);wl_surface_commit(b->surface);
  /* Flush before prefetch so CPU diagnostic work cannot retain a commit in
   * the client queue. Backpressure is a STOP, never an unbounded flush retry. */
  if(wl_display_flush(b->display)<0)return errno?-errno:-EIO;
  e=now(&f->flush_ns);if(e)return e;
  e=vt_finish_margin(f,i);if(e)return e;
 }
 e=vt_wait_frame(v,VC_COUNT-1u);if(e)return e;
 e=deadline(&end,1000000000ull);if(!e)e=pump(b,end,NULL,0);if(e)return e;
 return now(&v->end_ns);
}
static int vt_detach(struct vt_client *v)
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
 for(uint32_t i=0;i<VC_SLOTS;++i)if(v->ring->slots[i].phase==VC_CONSUMER){
  e=deadline(&end,2000000000ull);if(!e)e=pump(b,end,&v->buffers[i].free,1);if(e)return e;
 }
 for(uint32_t i=0;i<VC_SLOTS;++i)if(v->buffers[i].proxy){wl_buffer_destroy(v->buffers[i].proxy);v->buffers[i].proxy=NULL;}
 v->buffer_objects_destroyed=1;e=synchronize(b,1);if(!e){b->restored_sync=1;b->final_sync_ack_ns=b->sync_event_ns;}return e;
}
static int vt_report(struct vt_client *v,int error,int uncertain)
{
 struct vc_context *c=v->ring;struct vt_gst *p=v->producer;GString *s=g_string_new(NULL);int result;
 if(!s)return -ENOMEM;
 g_string_append_printf(s,"{\"case\":589827,\"state\":%d,\"error\":%d,\"cleanup_error\":%d,\"count\":333,\"submissions\":%u,\"source_imports\":%u,\"source_releases\":%u,\"commits\":%u,\"presented\":%u,\"setup_complete\":%s,\"private_cleanup_called\":%s,\"roles_destroyed\":%s,\"role_removed_acknowledged\":%s,\"restored_sync\":%s,\"buffer_objects_destroyed\":%s,\"producer_finished\":%s,\"producer_eos\":%s,\"producer_pushed\":%u,\"producer_pulled\":%u,\"producer_released\":%u,\"producer_stop_error\":%d,\"panel60_qualified\":false,\"observer_required\":true,\"replacement_presentation_observed\":false,",
 uncertain?9:error?8:7,error,v->b.cleanup_error,c->submissions,c->source_imports,c->source_releases,v->commit_attempts,v->presented_total,c->setup_complete?"true":"false",c->cleanup_called?"true":"false",v->b.roles_destroyed?"true":"false",v->b.lease.role_removed_acknowledged?"true":"false",v->b.restored_sync?"true":"false",v->buffer_objects_destroyed?"true":"false",p->finished?"true":"false",p->eos?"true":"false",p->pushed,p->pulled,p->released_samples,p->b.stop_error);
 g_string_append_printf(s,"\"event_clock_error\":%d,\"registry_mask\":%u,\"outputs\":%u,\"seats\":%u,\"clock_id\":%u,\"linear_xrgb\":%s,\"peer_pid\":%u,\"peer_uid\":%u,\"render_opens\":%u,\"render_close_calls\":%u,\"producer_release_calls\":%u,\"producer_read_start\":%u,\"producer_read_end\":%u,\"producer_readbacks\":%u,\"producer_sync_error\":%d,\"producer_unmap_error\":%d,\"input_sha256\":",
 v->b.event_clock_error,v->b.g.globals,v->b.g.outputs,v->b.g.seats,v->b.g.clock_id,v->b.g.linear_xrgb?"true":"false",v->b.g.peer_pid,v->b.g.peer_uid,c->render_opens,c->render_close_calls,p->release_calls,p->b.read_start,p->b.read_end,p->b.readbacks,p->b.sync_error,p->b.unmap_error);
 string(s,p->b.input_sha256);g_string_append(s,",\"memory_context\":[");
 for(unsigned i=0;i<3;++i)g_string_append_printf(s,"%s{\"phase\":%u,\"valid\":%s,\"timestamp_ns\":%"PRIu64",\"CmaTotal_kB\":%"PRIu64",\"CmaFree_kB\":%"PRIu64",\"MemAvailable_kB\":%"PRIu64"}",i?",":"",i,v->memory[i].valid?"true":"false",v->memory[i].timestamp_ns,v->memory[i].cma_total_kb,v->memory[i].cma_free_kb,v->memory[i].available_kb);
 g_string_append(s,"],\"frames\":[");
 for(uint32_t i=0;i<VC_COUNT;++i){const struct vc_frame *f=&c->frames[i];const struct vt_feedback *w=&v->frames[i];
  g_string_append_printf(s,"%s{\"index\":%u,\"slot\":%u,\"generation\":%"PRIu64",\"pts_ns\":%"PRIu64",\"stage\":%u,\"diagnostic\":%s,\"acquire_attempts\":%u,\"fence_status\":%d,\"pixel_match\":%s,\"source_unchanged\":%s,\"source_crc32\":%u,\"target_crc32\":%u,\"mismatches\":%u,\"guards\":%u,\"source_device\":%"PRIu64",\"source_inode\":%"PRIu64",\"acquire_begin_ns\":%"PRIu64",\"source_ready_ns\":%"PRIu64",\"submit_ns\":%"PRIu64",\"fence_ns\":%"PRIu64",\"owner_read_begin_ns\":%"PRIu64",\"owner_read_end_ns\":%"PRIu64",\"compare_end_ns\":%"PRIu64",\"source_snapshot_end_ns\":%"PRIu64",\"source_retired_ns\":%"PRIu64",\"commit_ns\":%"PRIu64",\"flush_ns\":%"PRIu64",\"presentation_ns\":%"PRIu64",\"presentation_receive_ns\":%"PRIu64",\"sequence\":%"PRIu64",\"kind\":%u,\"refresh_ns\":%u,\"presented\":%u,\"discarded\":%u,\"release_receive_ns\":%"PRIu64",\"reused_release_receive_ns\":%"PRIu64",\"advisory_deadline_ns\":%"PRIu64",\"enqueue_margin_ns\":%"PRId64",\"flush_margin_ns\":%"PRId64"}",
 i?",":"",i,f->slot,f->generation,f->pts,f->stage,f->diagnostic?"true":"false",f->acquire_attempts,f->fence_status,f->pixel_match?"true":"false",f->source_unchanged?"true":"false",f->source_crc,f->target_crc,f->mismatches,f->guard_mismatches,f->source.storage_device,f->source.storage_inode,f->acquire_begin_ns,f->source_ready_ns,f->submit_ns,f->fence_ns,f->owner_read_begin_ns,f->owner_read_end_ns,f->compare_end_ns,f->source_snapshot_end_ns,f->source_retired_ns,w->commit_ns,w->flush_ns,w->timestamp_ns,w->receive_ns,w->sequence,w->kind,w->refresh_ns,w->presented,w->discarded,w->release_ns,w->reused_release_ns,w->deadline_ns,w->enqueue_margin_ns,w->flush_margin_ns);
 }
 g_string_append(s,"],\"slots\":[");
 for(uint32_t i=0;i<VC_SLOTS;++i){const struct vc_slot *slot=&c->slots[i];const struct ld_result *id=&slot->result.identity;
  g_string_append_printf(s,"%s{\"slot\":%u,\"commits\":%u,\"releases\":%u,\"phase\":%d,\"target_device\":%"PRIu64",\"target_inode\":%"PRIu64",\"allocations\":%u,\"mappings\":%u,\"exports\":%u,\"read_start\":%u,\"read_end\":%u,\"core\":%u,\"model\":%"PRIu64",\"revision\":%"PRIu64",\"product\":%"PRIu64",\"customer\":%"PRIu64",\"eco\":%"PRIu64",\"features\":[",
   i?",":"",i,slot->commits,slot->releases,slot->phase,slot->result.storage_device,slot->result.storage_inode,slot->result.owner_allocations,slot->result.owner_mappings,slot->result.prime_exports,slot->result.read_start,slot->result.read_end,id->core,id->model,id->revision,id->product,id->customer,id->eco);
  for(unsigned j=0;j<13;++j)g_string_append_printf(s,"%s%u",j?",":"",id->features[j]);
  g_string_append(s,"]}");
 }

 g_string_append(s,"],\"measured_first\":32,\"measured_count\":300,\"repaint_window_assumed_ns\":7000000,\"advisory_deadline_is_server_processing_proof\":false,\"producer_message\":");string(s,p->b.error_message);g_string_append(s,"}\n");result=fputs(s->str,stdout)==EOF || fflush(stdout);g_string_free(s,TRUE);return result?-EIO:0;
}
#ifndef VT_NO_MAIN
int main(int argc,char **argv)
{
 struct vt_client *v;struct vc_context *c;struct vt_gst *p;struct vc_producer producer;const struct lt_ops *ops;struct lm_owner_ops owner[2];uint8_t *before,*after,*expected,*target_readback;struct sigaction action={0};int e,uncertain=0;
 if(argc!=7 || strcmp(argv[1],"--device") || strcmp(argv[2],"/dev/dri/renderD128") || strcmp(argv[3],"--case") || strcmp(argv[4],"visible-cadence-333") || strcmp(argv[5],"--timeout-ms") || strcmp(argv[6],"500"))return 2;
 action.sa_handler=stop_signal;sigemptyset(&action.sa_mask);if(sigaction(SIGTERM,&action,NULL) || sigaction(SIGINT,&action,NULL))return 2;action.sa_handler=SIG_IGN;if(sigaction(SIGPIPE,&action,NULL))return 2;
 v=calloc(1,sizeof(*v));c=calloc(1,sizeof(*c));p=calloc(1,sizeof(*p));before=malloc(LD_PACKED_BYTES);after=malloc(LD_PACKED_BYTES);expected=malloc(LM_TARGET_BYTES);target_readback=malloc(LM_TARGET_BYTES);
 if(!v || !c || !p || !before || !after || !expected || !target_readback){free(v);free(c);free(p);free(before);free(after);free(expected);free(target_readback);return 2;}
 v->ring=c;v->producer=p;vt_gst_init(p,&producer);ops=ld_linux_ops();for(unsigned i=0;i<2;++i)owner[i]=*lm_linux_owner();vc_init(c,ops,owner,&producer,vt_predictions,before,after,expected,target_readback);
 e=vt_run(v);if(c->quarantined)uncertain=1;
 if(!uncertain && v->b.display){int cleanup=vt_detach(v);if(cleanup){v->b.cleanup_error=cleanup;if(!e)e=cleanup;}}
 for(unsigned i=0;i<2;++i)if(c->slots[i].phase==VC_CONSUMER)uncertain=1;
 if(!uncertain && c->used){int cleanup=vc_cleanup(c);if(cleanup){v->b.cleanup_error=cleanup;if(!e)e=cleanup;}}
 if(!uncertain){int metadata=vt_memory_read(&v->memory[2]);if(metadata && !e)e=metadata;}
 if(!e && (v->b.fatal || v->b.event_clock_error || !v->b.restored_sync || c->failed || !p->finished || !p->eos || p->pushed!=333 || p->pulled!=333 || p->released_samples!=333 || c->submissions!=333 || c->source_imports!=333 || c->source_releases!=333 || v->presented_total!=333))e=-EPROTO;
 if(vt_report(v,e,uncertain))e=-EIO;
 if(uncertain || p->b.stop_error){fputs("Resources/graph retained until process exit; no retry/reset/reuse.\n",stderr);return uncertain?3:1;}
 if(v->b.display)wl_display_disconnect(v->b.display);
 free(v);free(c);free(p);free(before);free(after);free(expected);free(target_readback);return e?1:0;
}
#endif
