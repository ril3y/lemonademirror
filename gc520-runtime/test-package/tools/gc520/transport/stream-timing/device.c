/* SPDX-License-Identifier: MIT */
#include "timing.h"
#include "../stream/stream_gst.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct real {struct ls_gst stream;struct ld_producer api;};
static int acquire(void *user,uint32_t index,struct ld_source *source,uint64_t *pts,uint64_t *generation)
{
 struct real *r=user;int e=ls_gst_expect(&r->stream,index);if(e)return e;
 e=r->api.acquire(r->api.user,source);*pts=r->stream.last_pts;*generation=r->stream.last_generation;return e;
}
static int snapshot(void *user,const struct ld_source *source,uint8_t *out,size_t bytes)
{struct real *r=user;return r->api.snapshot(r->api.user,source,out,bytes);}
static int release(void *user){struct real *r=user;return r->api.release(r->api.user);}
static int finish(void *user,int complete){struct real *r=user;return ls_gst_finish(&r->stream,complete);}
static void string(GString *out,const char *text)
{
 g_string_append_c(out,'"');
 for(const unsigned char *p=(const unsigned char *)text;*p;++p){
  if(*p=='"' || *p=='\\')g_string_append_c(out,'\\');
  if(*p<32u || *p>=127u)g_string_append_printf(out,"\\u%04x",(unsigned)*p);
  else g_string_append_c(out,(char)*p);
 }
 g_string_append_c(out,'"');
}
static int report(const struct lq_result *r,const struct real *real)
{
 const struct ls_gst *p=&real->stream;const struct ld_result *id=&r->identity;GString *s=g_string_new(NULL);int e;
 if(!s)return -ENOMEM;
 g_string_append_printf(s,"{\"case\":%u,\"state\":%d,\"error\":%d,\"cleanup_error\":%d,\"finish_called\":%s,"
  "\"planned\":32,\"attempted\":%u,\"completed\":%u,\"retired\":%u,\"imports\":%u,\"releases\":%u,"
  "\"allocated\":%u,\"mapped\":%u,\"reused\":%u,\"unique\":%u,\"diagnostic_frames\":%u,\"bytes_compared\":%"PRIu64","
  "\"start_ns\":%"PRIu64",\"end_ns\":%"PRIu64",\"core\":%u,\"model\":%"PRIu64",\"revision\":%"PRIu64","
  "\"product\":%"PRIu64",\"customer\":%"PRIu64",\"eco\":%"PRIu64",\"features\":[",
  LQ_CASE,r->state,r->error,r->cleanup_error,r->finish_called?"true":"false",r->attempted,r->completed,r->retired,r->imports,r->releases,
  r->allocated,r->mapped,r->reused,r->unique,r->diagnostic_frames,r->bytes_compared,r->start,r->end,id->core,id->model,id->revision,id->product,id->customer,id->eco);
 for(unsigned i=0;i<13;++i)g_string_append_printf(s,"%s%u",i?",":"",id->features[i]);
 g_string_append(s,"],\"frames\":[");
 for(unsigned i=0;i<r->attempted && i<LS_COUNT;++i){const struct lq_frame *f=&r->frames[i];const struct ld_source *b=&f->source;
  g_string_append_printf(s,"%s{\"index\":%u,\"stage\":%u,\"checked\":%s,\"error\":%d,\"cleanup_error\":%d,"
   "\"fence_checked\":%s,\"fence_status\":%d,\"pixel_match\":%s,\"source_unchanged\":%s,"
   "\"source_crc\":%u,\"target_crc\":%u,\"mismatches\":%u,\"guard_mismatches\":%u,"
   "\"pts_ns\":%"PRIu64",\"generation\":%"PRIu64",\"acquire_start_ns\":%"PRIu64",\"acquired_ns\":%"PRIu64","
   "\"ready_ns\":%"PRIu64",\"submitted_ns\":%"PRIu64",\"submit_return_ns\":%"PRIu64",\"completed_ns\":%"PRIu64",\"retired_ns\":%"PRIu64","
   "\"source\":{\"width\":%u,\"height\":%u,\"fourcc\":%u,\"modifier\":%"PRIu64",\"pitches\":[%u,%u],"
   "\"offsets\":[%"PRIu64",%"PRIu64"],\"fd_bytes\":%"PRIu64",\"memory_offset\":%"PRIu64",\"memory_bytes\":%"PRIu64","
   "\"storage_device\":%"PRIu64",\"storage_inode\":%"PRIu64",\"plane_count\":%u,\"memory_count\":%u,\"local_generation\":%"PRIu64","
   "\"crop\":[%u,%u,%u,%u],\"explicit_colorimetry\":%s,\"bt601_limited\":%s,\"dmabuf\":%s,\"producer_complete\":%s,"
   "\"lease_held_at_capture\":%s,\"progressive\":%s,\"square_pixels\":%s,\"linear_caps\":%s}}",
   i?",":"",f->index,f->stage,f->checked?"true":"false",f->error,f->cleanup_error,f->fence_checked?"true":"false",f->fence_status,
   f->pixel_match?"true":"false",f->source_unchanged?"true":"false",f->source_crc,f->target_crc,f->mismatches,f->guard_mismatches,
   f->pts,f->generation,f->acquire_start,f->acquired,f->ready,f->submitted,f->submit_return,f->completed,f->retired,
   b->width,b->height,b->fourcc,b->modifier,b->pitch[0],b->pitch[1],b->offset[0],b->offset[1],b->fd_bytes,b->memory_offset,b->memory_bytes,
   b->storage_device,b->storage_inode,b->plane_count,b->memory_count,b->generation,b->crop_x,b->crop_y,b->crop_width,b->crop_height,
   b->explicit_colorimetry?"true":"false",b->bt601_limited?"true":"false",b->dmabuf?"true":"false",b->producer_complete?"true":"false",
   b->lease_held?"true":"false",b->progressive?"true":"false",b->square_pixels?"true":"false",b->linear_caps?"true":"false");
 }
 g_string_append_printf(s,"],\"producer\":{\"stage\":%u,\"pushed\":%u,\"pulled\":%u,\"released_samples\":%u,\"release_calls\":%u,"
  "\"read_start\":%u,\"read_end\":%u,\"readbacks\":%u,\"allocation_queries\":%d,\"sync_error\":%d,\"unmap_error\":%d,\"stop_error\":%d,"
  "\"eos\":%s,\"finished\":%s,\"active\":%s,\"input_sha256\":",
  p->b.stage,p->pushed,p->pulled,p->released_samples,p->release_calls,p->b.read_start,p->b.read_end,p->b.readbacks,
  g_atomic_int_get(&p->b.allocation_queries),p->b.sync_error,p->b.unmap_error,p->b.stop_error,p->eos?"true":"false",p->finished?"true":"false",p->active?"true":"false");
 string(s,p->b.input_sha256);g_string_append(s,",\"last_caps\":");string(s,p->b.caps);g_string_append(s,",\"media_device\":");string(s,p->b.media_path);
 g_string_append(s,",\"message\":");string(s,p->b.error_message);
 g_string_append(s,"},\"retained_target\":true,\"all_frame_pixels_checked\":false,\"measured_indices\":[1,30],"
  "\"gpu_qualified\":false,\"scanout\":false,\"presentation_measured\":false,\"isolated_gpu_time\":false,\"nominal_input_rate\":[60,1]}\n");
 e=fputs(s->str,stdout)==EOF || fflush(stdout);g_string_free(s,TRUE);return e?-EIO:0;
}
int main(int argc,char **argv)
{
 struct real *real;struct lq_context *c;struct lq_result *r;struct lq_producer p;uint8_t *before,*after,*expected;int e;
 if(argc!=7 || strcmp(argv[1],"--device") || strcmp(argv[2],"/dev/dri/renderD128") ||
    strcmp(argv[3],"--case") || strcmp(argv[4],"decoded-601-ccw-timing32") || strcmp(argv[5],"--timeout-ms") || strcmp(argv[6],"500")){
  fputs("Fixed32-job timing prototype; separate watched operator session required.\n",stderr);return 2;}
 real=calloc(1,sizeof(*real));c=malloc(sizeof(*c));r=malloc(sizeof(*r));before=malloc(LD_PACKED_BYTES);after=malloc(LD_PACKED_BYTES);expected=malloc(LP_BO_BYTES);
 if(!real || !c || !r || !before || !after || !expected){free(real);free(c);free(r);free(before);free(after);free(expected);return 2;}
 ls_gst_init(&real->stream,&real->api);p=(struct lq_producer){real,acquire,snapshot,release,finish};
 lq_init(c,ld_linux_ops(),&p,before,after,expected);e=lq_run(c,r);
 if(!e && (real->stream.pushed!=32 || real->stream.pulled!=32 || real->stream.released_samples!=32 || real->stream.release_calls!=32 ||
    real->stream.b.read_start!=4 || real->stream.b.read_end!=4 || real->stream.b.readbacks!=4 || real->stream.b.sync_error ||
    real->stream.b.unmap_error || real->stream.b.stop_error || !real->stream.eos || !real->stream.finished || real->stream.active)){
  e=-EPROTO;r->error=e;r->state=LT_FAILED;}
 if(report(r,real)){fputs("Result output failed; stop.\n",stderr);e=-EIO;}
 if(c->gpu.state==LT_QUARANTINED || r->state==LT_QUARANTINED || !real->stream.finished){
  fputs("Resources retained until process exit; no retry/reuse/reset.\n",stderr);return r->state==LT_QUARANTINED?3:1;}
 free(real);free(c);free(r);free(before);free(after);free(expected);return e?1:0;
}
