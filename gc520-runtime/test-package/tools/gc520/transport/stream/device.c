/* SPDX-License-Identifier: MIT */
#include "stream_gst.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct real {
    struct ls_gst producer;struct ld_producer api;
    uint8_t *before,*after,*expected;
    struct ld_context *held_context;struct lt_packet *held_packet;struct ld_result *held_result;
};
static int frame(void *user,uint32_t index,struct ls_record *record)
{
    struct real *r=user;struct ld_context *c=NULL;struct lt_packet *p=NULL;struct ld_result *result=NULL;int e;
    record->index=index;e=ls_gst_expect(&r->producer,index);
    if(e){record->result.state=LT_FAILED;record->result.error=e;return e;}
    c=calloc(1,sizeof(*c));p=calloc(1,sizeof(*p));result=calloc(1,sizeof(*result));
    if(!c || !p || !result){free(c);free(p);free(result);record->result.state=LT_FAILED;record->result.error=-ENOMEM;return -ENOMEM;}
    ld_init(c,ld_linux_ops(),&r->api,r->before,r->after,r->expected);
    e=ld_execute(c,p,result);record->result=*result;
    record->pts=r->producer.last_pts;record->generation=r->producer.last_generation;
    record->metadata_width=r->producer.b.metadata_width;record->metadata_height=r->producer.b.metadata_height;
    memcpy(record->source_sha,r->producer.b.decoded_sha256,65);
    if(c->gpu.state==LT_QUARANTINED){r->held_context=c;r->held_packet=p;r->held_result=result;}
    else {free(c);free(p);free(result);}
    return e;
}
static int finish(void *user,int complete)
{struct real *r=user;return ls_gst_finish(&r->producer,complete);}
static int now(void *user,uint64_t *out)
{(void)user;return lp_linux_ops()->now_ns(NULL,out);}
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
static int report(const struct ls_result *r,const struct ls_gst *p)
{
    GString *s=g_string_new(NULL);int e;if(!s)return -ENOMEM;
    g_string_append_printf(s,"{\"case\":%u,\"state\":%d,\"error\":%d,\"cleanup_error\":%d,\"finish_called\":%s,"
      "\"planned\":32,\"attempted\":%u,\"verified\":%u,\"reused_storage_frames\":%u,\"unique_storage\":%u,"
      "\"bytes_compared\":%"PRIu64",\"started_ns\":%"PRIu64",\"finished_ns\":%"PRIu64",\"frames\":[",
      LS_CASE,r->state,r->error,r->cleanup_error,r->finish_called?"true":"false",r->attempted,r->verified,
      r->reused,r->unique_storage,r->bytes_compared,r->started_ns,r->finished_ns);
    for(unsigned i=0;i<r->attempted && i<LS_COUNT;++i){const struct ls_record *f=&r->frames[i];const struct ld_result *a=&f->result;
        const struct ld_source *b=&a->source;
        g_string_append_printf(s,"%s{\"index\":%u,\"generation\":%"PRIu64",\"pts_ns\":%"PRIu64",\"source_sha256\":",
            i?",":"",f->index,f->generation,f->pts);string(s,f->source_sha);
        g_string_append_printf(s,",\"state\":%d,\"error\":%d,\"cleanup_error\":%d,\"producer_release_error\":%d,"
          "\"stage\":%u,\"submit_attempts\":%u,\"prime_imports\":%u,\"owned_allocations\":%u,\"target_mappings\":%u,"
          "\"fence_checked\":%s,\"fence_status\":%d,\"pixel_match\":%s,\"source_unchanged\":%s,\"source_reads\":%u,"
          "\"packet_words\":%u,\"bands\":%u,\"bytes_compared\":%u,\"source_crc32\":%u,\"target_crc32\":%u,"
          "\"target_mismatches\":%u,\"target_guard_mismatches\":%u,\"core\":%u,\"model\":%"PRIu64","
          "\"revision\":%"PRIu64",\"product\":%"PRIu64",\"customer\":%"PRIu64",\"eco\":%"PRIu64",\"features\":[",
          a->state,a->error,a->cleanup_error,a->producer_release_error,a->stage,a->submit_attempts,a->prime_imports,
          a->owned_allocations,a->target_mappings,a->fence_checked?"true":"false",a->fence_status,
          a->pixel_match?"true":"false",a->source_unchanged?"true":"false",a->source_reads,a->packet_words,
          a->bands,a->bytes_compared,a->source_crc32,a->target_crc32,a->target_mismatches,a->target_guard_mismatches,
          a->core,a->model,a->revision,a->product,a->customer,a->eco);
        for(unsigned j=0;j<13;++j)g_string_append_printf(s,"%s%u",j?",":"",a->features[j]);
        g_string_append_printf(s,"],\"source\":{\"width\":%u,\"height\":%u,\"fourcc\":%u,\"modifier\":%"PRIu64","
          "\"pitches\":[%u,%u],\"offsets\":[%"PRIu64",%"PRIu64"],\"fd_bytes\":%"PRIu64","
          "\"memory_offset\":%"PRIu64",\"memory_bytes\":%"PRIu64",\"storage_device\":%"PRIu64",\"storage_inode\":%"PRIu64","
          "\"plane_count\":%u,\"memory_count\":%u,\"local_generation\":%"PRIu64",\"crop\":[%u,%u,%u,%u],"
          "\"metadata_width\":%u,\"metadata_height\":%u,\"explicit_colorimetry\":%s,\"bt601_limited\":%s,"
          "\"dmabuf\":%s,\"producer_complete\":%s,\"lease_held_at_capture\":%s,\"progressive\":%s,"
          "\"square_pixels\":%s,\"linear_caps\":%s}}",
          b->width,b->height,b->fourcc,b->modifier,b->pitch[0],b->pitch[1],b->offset[0],b->offset[1],b->fd_bytes,
          b->memory_offset,b->memory_bytes,b->storage_device,b->storage_inode,b->plane_count,b->memory_count,b->generation,
          b->crop_x,b->crop_y,b->crop_width,b->crop_height,f->metadata_width,f->metadata_height,
          b->explicit_colorimetry?"true":"false",b->bt601_limited?"true":"false",b->dmabuf?"true":"false",
          b->producer_complete?"true":"false",b->lease_held?"true":"false",b->progressive?"true":"false",
          b->square_pixels?"true":"false",b->linear_caps?"true":"false");
    }
    g_string_append_printf(s,"],\"producer\":{\"stage\":%u,\"pushed\":%u,\"pulled\":%u,\"released_samples\":%u,"
      "\"release_calls\":%u,\"read_start\":%u,\"read_end\":%u,\"readbacks\":%u,\"allocation_queries\":%d,"
      "\"sync_error\":%d,\"unmap_error\":%d,\"stop_error\":%d,\"eos\":%s,\"finished\":%s,\"active\":%s,\"input_sha256\":",
      p->b.stage,p->pushed,p->pulled,p->released_samples,p->release_calls,p->b.read_start,p->b.read_end,p->b.readbacks,
      g_atomic_int_get(&p->b.allocation_queries),p->b.sync_error,p->b.unmap_error,p->b.stop_error,
      p->eos?"true":"false",p->finished?"true":"false",p->active?"true":"false");
    string(s,p->b.input_sha256);g_string_append(s,",\"last_caps\":");string(s,p->b.caps);
    g_string_append(s,",\"media_device\":");string(s,p->b.media_path);g_string_append(s,",\"message\":");string(s,p->b.error_message);
    g_string_append_printf(s,"},\"gpu_qualified\":false,\"scanout\":false,\"presentation_measured\":false,"
      "\"throughput_measured\":false,\"retained_target\":false,\"per_frame_full_pixels_checked\":%s,\"nominal_input_rate\":[60,1]}\n",
      r->verified==LS_COUNT?"true":"false");
    e=fputs(s->str,stdout)==EOF || fflush(stdout);g_string_free(s,TRUE);return e?-EIO:0;
}
int main(int argc,char **argv)
{
    struct real *real;struct ls_result *r;struct ls_ops ops;int e;
    if(argc!=7 || strcmp(argv[1],"--device") || strcmp(argv[2],"/dev/dri/renderD128") ||
       strcmp(argv[3],"--case") || strcmp(argv[4],"decoded-601-ccw-32") || strcmp(argv[5],"--timeout-ms") || strcmp(argv[6],"500")){
        fputs("Fixed32-job correctness prototype; separate watched operator session required.\n",stderr);return 2;}
    real=calloc(1,sizeof(*real));r=calloc(1,sizeof(*r));if(!real || !r){free(real);free(r);return 2;}
    real->before=malloc(LD_PACKED_BYTES);real->after=malloc(LD_PACKED_BYTES);real->expected=malloc(LP_BO_BYTES);
    if(!real->before || !real->after || !real->expected){free(real->before);free(real->after);free(real->expected);free(real);free(r);return 2;}
    ls_gst_init(&real->producer,&real->api);ops=(struct ls_ops){real,frame,finish,now};e=ls_run(&ops,r);
    if(!e && (real->producer.pushed!=LS_COUNT || real->producer.pulled!=LS_COUNT ||
       real->producer.released_samples!=LS_COUNT || real->producer.release_calls!=LS_COUNT ||
       real->producer.b.read_start!=LS_COUNT*2u || real->producer.b.read_end!=LS_COUNT*2u ||
       real->producer.b.readbacks!=LS_COUNT*2u || real->producer.b.sync_error || real->producer.b.unmap_error ||
       real->producer.b.stop_error || !real->producer.eos || !real->producer.finished || real->producer.active)){
        e=-EPROTO;r->error=e;r->state=LT_FAILED;
    }
    if(report(r,&real->producer)){fputs("Result output failed; stop.\n",stderr);e=-EIO;}
    if(r->state==LT_QUARANTINED || real->held_context || !real->producer.finished){
        int exitcode=r->state==LT_QUARANTINED?3:1;
        fputs("Resources retained until process exit; no retry/reuse/reset.\n",stderr);return exitcode;
    }
    free(real->before);free(real->after);free(real->expected);free(real);free(r);return e?1:0;
}
