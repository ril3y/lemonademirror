/* SPDX-License-Identifier: MIT */
#include "timing.h"
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
struct timing_writer {char *p;size_t n,pos;int error;};
static void put(struct timing_writer *w,const char *fmt,...)
{
    va_list ap;int n;if(w->error)return;
    va_start(ap,fmt);n=vsnprintf(w->p+w->pos,w->n-w->pos,fmt,ap);va_end(ap);
    if(n<0 || (size_t)n>=w->n-w->pos){w->error=-ENOSPC;return;}w->pos+=(size_t)n;
}
int lp_timing_json(char *p,size_t n,const struct lp_timing_result *r)
{
    char base[LP_JSON_BYTES];struct timing_writer w={p,n,0,0};unsigned i;uint64_t sum=0,min=UINT64_MAX,max=0;
    if(!p || !n || !r)return -EINVAL;
    p[0]=0;
    if(r->recorded_jobs>LP_TIMING_JOBS || r->completed_jobs>LP_TIMING_JOBS || r->recorded_jobs>r->completed_jobs)return -EINVAL;
    if(lp_json(base,sizeof(base),&r->base))return -EINVAL;
    put(&w,"{\"case\":%u,\"clock\":\"CLOCK_MONOTONIC\",\"metric\":\"host-submit-to-known-fence\",\"planned_jobs\":17,\"warmup_jobs\":1,\"completed_jobs\":%u,\"recorded_jobs\":%u,\"operation_result\":%s,\"samples\":[",LP_TIMING_CASE,r->completed_jobs,r->recorded_jobs,base);
    for(i=0;i<r->recorded_jobs;++i){const struct lp_timing_sample *s=&r->samples[i];
        put(&w,"%s{\"ordinal\":%u,\"warmup\":%s,\"start_ns\":%llu,\"ioctl_return_ns\":%llu,\"completion_ns\":%llu,\"submit_to_completion_ns\":%llu,\"completion_interval_ns\":%llu}",i?",":"",i,i?"false":"true",(unsigned long long)s->start_ns,(unsigned long long)s->return_ns,(unsigned long long)s->completion_ns,(unsigned long long)s->latency_ns,(unsigned long long)s->interval_ns);
        if(i){if(UINT64_MAX-sum<s->latency_ns){w.error=-EINVAL;break;}sum+=s->latency_ns;
            if(s->latency_ns<min)min=s->latency_ns;
            if(s->latency_ns>max)max=s->latency_ns;}
    }
    put(&w,"],\"measured_summary\":");
    if(r->recorded_jobs==LP_TIMING_JOBS)put(&w,"{\"count\":16,\"min_ns\":%llu,\"mean_ns\":%llu,\"max_ns\":%llu}",(unsigned long long)min,(unsigned long long)(sum/16u),(unsigned long long)max);
    else put(&w,"null");
    put(&w,",\"gpu_hardware_time\":false,\"presentation_measured\":false,\"intermediate_pixels_checked\":false,\"scanout\":false,\"gpu_qualified\":false}\n");
    if(w.error)p[0]=0;
    return w.error;
}
