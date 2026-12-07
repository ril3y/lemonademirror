/* SPDX-License-Identifier: MIT */
#include "panel.h"
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
struct writer { char *p;size_t n,pos;int error; };
static void put(struct writer *w,const char *fmt,...)
{
    va_list ap;int n;
    if(w->error)return;
    va_start(ap,fmt);n=vsnprintf(w->p+w->pos,w->n-w->pos,fmt,ap);va_end(ap);
    if(n<0 || (size_t)n>=w->n-w->pos){w->error=-ENOSPC;return;}w->pos+=(size_t)n;
}
int lp_json(char *p,size_t n,const struct lp_result *r)
{
    struct writer w={p,n,0,0};unsigned i,j;
    if(!p || !n || !r)return -EINVAL;
    p[0]=0;
    for(i=0;i<2;++i)if(r->view[i].sample_count>LP_SAMPLES)return -EINVAL;
    put(&w,"{\"case\":%u,\"state\":%u,\"error\":%d,\"cleanup_error\":%d,\"stage\":%u,\"core\":%u,",LP_CASE,(unsigned)r->state,r->error,r->cleanup_error,r->stage,r->core);
    put(&w,"\"model\":%llu,\"revision\":%llu,\"product\":%llu,\"customer\":%llu,\"eco\":%llu,\"features\":[",(unsigned long long)r->model,(unsigned long long)r->revision,(unsigned long long)r->product,(unsigned long long)r->customer,(unsigned long long)r->eco);
    for(i=0;i<13;++i)put(&w,"%s%u",i?",":"",r->features[i]);
    put(&w,"],\"pixel_match\":%s,\"fence_checked\":%s,\"fence_status\":%d,\"bytes_compared\":%u,\"submit_attempts\":%u,\"requested_allocation_bytes_each\":%u,\"allocated_bos\":%u,\"mapped_bos\":%u,\"bands\":%u,\"packet_words\":%u,\"scanout\":false,\"gpu_qualified\":false,",r->pixel_match?"true":"false",r->fence_checked?"true":"false",r->fence_status,r->bytes_compared,r->submit_attempts,LP_BO_BYTES,r->allocated_bos,r->mapped_bos,r->bands,r->packet_words);
    put(&w,"\"expected_source_crc32\":1748131220,\"expected_target_crc32\":3052559025,\"views\":[");
    for(i=0;i<2;++i){const struct lp_view *v=&r->view[i];
        put(&w,"%s{\"role\":\"%s\",\"bytes\":%u,\"crc32\":%u,\"match\":%s,\"fini_error\":%d,\"mismatches\":%u,\"guard_mismatches\":%u,\"samples\":[",i?",":"",i?"source":"target",v->bytes,v->crc32,v->match<0?"null":v->match?"true":"false",v->fini_error,v->mismatches,v->guard_mismatches);
        for(j=0;j<v->sample_count;++j)put(&w,"%s{\"offset\":%u,\"expected\":%u,\"actual\":%u}",j?",":"",v->samples[j].offset,(unsigned)v->samples[j].expected,(unsigned)v->samples[j].actual);
        put(&w,"]}");
    }
    put(&w,"]}\n");if(w.error)p[0]=0;return w.error;
}
