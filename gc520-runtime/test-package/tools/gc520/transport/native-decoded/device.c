/* SPDX-License-Identifier: MIT */
#include "native.h"
#include "../decoded/gst_producer.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void string(GString *s,const char *text)
{
 g_string_append_c(s,'"');for(const unsigned char *p=(const unsigned char *)text;*p;++p){
  if(*p=='"' || *p=='\\')g_string_append_c(s,'\\');
  if(*p<32 || *p>=127)g_string_append_printf(s,"\\u%04x",(unsigned)*p);else g_string_append_c(s,(char)*p);
 }g_string_append_c(s,'"');
}
static int report(const struct lx_context *c,const struct lx_result *r,const struct ld_gst *p)
{
 const struct lm_result *o=&r->owner;const struct ld_result *id=&o->identity;const struct ld_source *b=&r->source;const struct lp_view *v=&o->view[0];
 GString *s=g_string_new(NULL);int e;if(!s)return -1;
 g_string_append_printf(s,"{\"case\":%u,\"state\":%d,\"error\":%d,\"cleanup_error\":%d,\"release_error\":%d,\"stage\":%u,"
 "\"submit_attempts\":%u,\"source_imports\":%u,\"target_imports\":%u,\"source_reads\":%u,\"source_crc32\":%u,"
 "\"fence_checked\":%s,\"fence_status\":%d,\"pixel_match\":%s,\"source_unchanged\":%s,\"bytes_compared\":%u,"
 "\"packet_words\":%u,\"bands\":%u,\"core\":%u,\"model\":%"PRIu64",\"revision\":%"PRIu64",\"product\":%"PRIu64",\"customer\":%"PRIu64",\"eco\":%"PRIu64",\"features\":[",
 LX_CASE,r->state,r->error,r->cleanup_error,r->release_error,r->stage,r->submit_attempts,r->source_imports,r->target_imports,r->source_reads,r->source_crc,
 r->fence_checked?"true":"false",r->fence_status,r->pixel_match?"true":"false",r->source_unchanged?"true":"false",r->bytes_compared,r->packet_words,r->bands,
 id->core,id->model,id->revision,id->product,id->customer,id->eco);
 for(unsigned i=0;i<13;++i)g_string_append_printf(s,"%s%u",i?",":"",id->features[i]);
 g_string_append_printf(s,"],\"owner\":{\"stage\":%u,\"allocations\":%u,\"mappings\":%u,\"exports\":%u,"
 "\"width\":%u,\"height\":%u,\"bpp\":%u,\"pitch\":%u,\"logical_bytes\":%"PRIu64",\"fd_bytes\":%"PRIu64","
 "\"storage_device\":%"PRIu64",\"storage_inode\":%"PRIu64",\"write_start\":%u,\"write_end\":%u,\"read_start\":%u,\"read_end\":%u,"
 "\"view\":{\"bytes\":%u,\"crc32\":%u,\"mismatches\":%u,\"guard_mismatches\":%u,\"match\":%s,\"samples\":[",
 o->stage,o->owner_allocations,o->owner_mappings,o->prime_exports,o->allocation.width,o->allocation.height,o->allocation.bpp,o->allocation.pitch,
 (uint64_t)o->allocation.size,o->fd_bytes,o->storage_device,o->storage_inode,o->write_start,o->write_end,o->read_start,o->read_end,
 v->bytes,v->crc32,v->mismatches,v->guard_mismatches,v->match?"true":"false");
 for(unsigned i=0;i<v->sample_count;++i)g_string_append_printf(s,"%s[%u,%u,%u]",i?",":"",v->samples[i].offset,v->samples[i].expected,v->samples[i].actual);
 g_string_append_printf(s,"]}},\"source\":{\"width\":%u,\"height\":%u,\"fourcc\":%u,\"modifier\":%"PRIu64",\"pitches\":[%u,%u],"
 "\"offsets\":[%"PRIu64",%"PRIu64"],\"fd_bytes\":%"PRIu64",\"memory_offset\":%"PRIu64",\"memory_bytes\":%"PRIu64","
 "\"storage_device\":%"PRIu64",\"storage_inode\":%"PRIu64",\"planes\":%u,\"memories\":%u,\"generation\":%"PRIu64","
 "\"crop\":[%u,%u,%u,%u],\"explicit_colorimetry\":%s,\"bt601_limited\":%s,\"dmabuf\":%s,\"producer_complete\":%s,"
 "\"lease_held_at_capture\":%s,\"progressive\":%s,\"square_pixels\":%s,\"linear_caps\":%s},",
 b->width,b->height,b->fourcc,b->modifier,b->pitch[0],b->pitch[1],b->offset[0],b->offset[1],b->fd_bytes,b->memory_offset,b->memory_bytes,
 b->storage_device,b->storage_inode,b->plane_count,b->memory_count,b->generation,b->crop_x,b->crop_y,b->crop_width,b->crop_height,
 b->explicit_colorimetry?"true":"false",b->bt601_limited?"true":"false",b->dmabuf?"true":"false",b->producer_complete?"true":"false",
 b->lease_held?"true":"false",b->progressive?"true":"false",b->square_pixels?"true":"false",b->linear_caps?"true":"false");
 g_string_append_printf(s,"\"producer\":{\"stage\":%u,\"acquire_attempted\":%s,\"release_called\":%s,\"released\":%s,"
 "\"read_start\":%u,\"read_end\":%u,\"readbacks\":%u,\"sync_error\":%d,\"unmap_error\":%d,\"stop_error\":%d,"
 "\"metadata_width\":%u,\"metadata_height\":%u,\"allocation_queries\":%d,\"input_sha256\":",
 p->stage,c->acquire_attempted?"true":"false",c->release_called?"true":"false",p->released?"true":"false",
 p->read_start,p->read_end,p->readbacks,p->sync_error,p->unmap_error,p->stop_error,p->metadata_width,p->metadata_height,g_atomic_int_get(&p->allocation_queries));
 string(s,p->input_sha256);g_string_append(s,",\"decoded_sha256\":");string(s,p->decoded_sha256);g_string_append(s,",\"caps\":");string(s,p->caps);
 g_string_append(s,",\"media_device\":");string(s,p->media_path);g_string_append(s,",\"message\":");string(s,p->error_message);
 g_string_append(s,"},\"owned_GPU_allocations\":0,\"GPU_mappings\":0,\"framebuffer_created\":false,\"display_control_requested\":false,"
 "\"scanout\":false,\"gpu_qualified\":false,\"scope\":\"one-paused-decoded-frame-to-native-mxsfb-DMA-RAM\"}\n");
 e=fputs(s->str,stdout)==EOF || fflush(stdout);g_string_free(s,TRUE);return e?-1:0;
}
int main(int argc,char **argv)
{
 struct lx_context *c;struct lx_result *r;struct ld_gst *p;struct ld_producer api;uint8_t *before,*after,*expected;int e;
 if(argc!=7 || strcmp(argv[1],"--device") || strcmp(argv[2],"/dev/dri/renderD128") || strcmp(argv[3],"--case") ||
    strcmp(argv[4],"decoded-native-601-ccw") || strcmp(argv[5],"--timeout-ms") || strcmp(argv[6],"500")){
  fputs("One fixed paused decoded-frame/native-target RAM job; separate watched session required.\n",stderr);return 2;}
 c=malloc(sizeof(*c));r=malloc(sizeof(*r));p=malloc(sizeof(*p));before=malloc(LD_PACKED_BYTES);after=malloc(LD_PACKED_BYTES);expected=malloc(LM_TARGET_BYTES);
 if(!c || !r || !p || !before || !after || !expected){free(c);free(r);free(p);free(before);free(after);free(expected);return 2;}
 ld_gst_init(p,&api);api.release=lx_gst_release;
 lx_init(c,ld_linux_ops(),lm_linux_owner(),&api,before,after,expected);e=lx_execute(c,r);
 if(report(c,r,p)){fputs("Result output failed; stop.\n",stderr);e=-1;}
 if(c->target.gpu.state==LT_QUARANTINED || p->stop_error){
  fputs("Graph/context retained until process exit; no retry/reuse/reset.\n",stderr);return c->target.gpu.state==LT_QUARANTINED?3:1;}
 free(c);free(r);free(p);free(before);free(after);free(expected);return e?1:0;
}
