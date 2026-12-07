/* SPDX-License-Identifier: MIT */
#include "gst_producer.h"
#include "fixture.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
static int report(const struct ld_result *r,const struct ld_gst *p)
{
    const struct ld_source *s=&r->source;GString *out=g_string_new(NULL);int e;
    if(!out)return -1;
    g_string_append_printf(out,"{\"case\":%u,\"state\":%d,\"error\":%d,\"cleanup_error\":%d,"
        "\"producer_release_error\":%d,\"stage\":%u,\"producer_stage\":%u,\"submit_attempts\":%u,"
        "\"fence_checked\":%s,\"fence_status\":%d,\"pixel_match\":%s,\"source_unchanged\":%s,"
        "\"bytes_compared\":%u,\"source_reads\":%u,\"prime_imports\":%u,\"owned_allocations\":%u,\"target_mappings\":%u,\"packet_words\":%u,\"bands\":%u,"
        "\"source_crc32\":%u,\"target_crc32\":%u,\"target_mismatches\":%u,\"target_guard_mismatches\":%u,"
        "\"core\":%u,\"model\":%"PRIu64",\"revision\":%"PRIu64",\"product\":%"PRIu64",\"customer\":%"PRIu64",\"eco\":%"PRIu64",\"features\":[",
        LD_CASE,r->state,r->error,r->cleanup_error,r->producer_release_error,r->stage,p->stage,r->submit_attempts,
        r->fence_checked?"true":"false",r->fence_status,r->pixel_match?"true":"false",r->source_unchanged?"true":"false",
        r->bytes_compared,r->source_reads,r->prime_imports,r->owned_allocations,r->target_mappings,r->packet_words,r->bands,r->source_crc32,r->target_crc32,
        r->target_mismatches,r->target_guard_mismatches,r->core,r->model,r->revision,r->product,r->customer,r->eco);
    for(unsigned i=0;i<13;++i)g_string_append_printf(out,"%s%u",i?",":"",r->features[i]);
    g_string_append_printf(out,"],\"source\":{\"width\":%u,\"height\":%u,\"fourcc\":%u,\"modifier\":%"PRIu64","
        "\"pitches\":[%u,%u],\"offsets\":[%"PRIu64",%"PRIu64"],\"fd_bytes\":%"PRIu64","
        "\"memory_offset\":%"PRIu64",\"memory_bytes\":%"PRIu64",\"storage_device\":%"PRIu64",\"storage_inode\":%"PRIu64","
        "\"plane_count\":%u,\"memory_count\":%u,\"explicit_colorimetry\":%s,\"bt601_limited\":%s,"
        "\"metadata_width\":%u,\"metadata_height\":%u,\"generation\":%"PRIu64",\"crop\":[%u,%u,%u,%u],"
        "\"dmabuf\":%s,\"producer_complete\":%s,\"progressive\":%s,\"square_pixels\":%s,\"linear_caps\":%s},\"producer\":{\"allocation_queries\":%d,"
        "\"read_start\":%u,\"read_end\":%u,\"readbacks\":%u,\"sync_error\":%d,\"unmap_error\":%d,\"stop_error\":%d,\"released\":%s,\"input_sha256\":",
        s->width,s->height,s->fourcc,s->modifier,s->pitch[0],s->pitch[1],s->offset[0],s->offset[1],s->fd_bytes,
        s->memory_offset,s->memory_bytes,s->storage_device,s->storage_inode,s->plane_count,s->memory_count,
        s->explicit_colorimetry?"true":"false",s->bt601_limited?"true":"false",p->metadata_width,p->metadata_height,
        s->generation,s->crop_x,s->crop_y,s->crop_width,s->crop_height,s->dmabuf?"true":"false",s->producer_complete?"true":"false",
        s->progressive?"true":"false",s->square_pixels?"true":"false",s->linear_caps?"true":"false",
        g_atomic_int_get(&p->allocation_queries),p->read_start,p->read_end,p->readbacks,p->sync_error,p->unmap_error,p->stop_error,p->released?"true":"false");
    string(out,p->input_sha256);g_string_append(out,",\"decoded_sha256\":");string(out,p->decoded_sha256);
    g_string_append(out,",\"caps\":");string(out,p->caps);g_string_append(out,",\"media_device\":");string(out,p->media_path);
    g_string_append(out,",\"message\":");string(out,p->error_message);
    g_string_append(out,"},\"gpu_qualified\":false,\"scanout\":false,\"presentation_measured\":false,"
        "\"cpu_source_upload\":false,\"decoded_source_scope\":\"one-paused-G1-IDR-dmabuf\"}\n");
    e=fputs(out->str,stdout)==EOF || fflush(stdout);g_string_free(out,TRUE);return e?-1:0;
}
int main(int argc,char **argv)
{
    struct ld_context *c;struct ld_result *r;struct lt_packet *packet;
    struct ld_gst *producer;struct ld_producer api;uint8_t *before,*after,*expected;int e,state;
    if(argc!=7 || strcmp(argv[1],"--device") || strcmp(argv[2],"/dev/dri/renderD128") ||
       strcmp(argv[3],"--case") || strcmp(argv[4],"decoded-601-ccw") || strcmp(argv[5],"--timeout-ms") || strcmp(argv[6],"500")){
        fputs("Fixed prototype; separate watched operator session required.\n",stderr);return 2;
    }
    c=calloc(1,sizeof(*c));r=calloc(1,sizeof(*r));packet=calloc(1,sizeof(*packet));producer=calloc(1,sizeof(*producer));
    before=malloc(LD_PACKED_BYTES);after=malloc(LD_PACKED_BYTES);expected=malloc(LP_BO_BYTES);
    if(!c || !r || !packet || !producer || !before || !after || !expected){
        free(c);free(r);free(packet);free(producer);free(before);free(after);free(expected);return 2;
    }
    ld_gst_init(producer,&api);ld_init(c,ld_linux_ops(),&api,before,after,expected);
    e=ld_execute(c,packet,r);state=(int)c->gpu.state;
    if(report(r,producer)){fputs("Result output failed; stop, no retry.\n",stderr);e=1;}
    if(state==LT_QUARANTINED){
        /* Intentionally leak the entire producer/context graph until process
         * exit; NEVER call gst_deinit/stateNULL/unref/close/reset here. */
        fputs("INDETERMINATE: leases quarantined; stop, no retry/reuse/reset.\n",stderr);return 3;
    }
    free(c);free(r);free(packet);free(producer);free(before);free(after);free(expected);
    return e?1:0;
}
