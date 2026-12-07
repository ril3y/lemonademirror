/* SPDX-License-Identifier: MIT */
#include "stream.h"
#include <errno.h>
#include <string.h>
int ls_record_validate(const struct ls_record *f,uint32_t index)
{
    static const uint32_t features[13]={0xe02c7eca,0xe9399eff,0xfe1fb2db,0xceff0080,0x10000005,0,0x20000,0,0,0,0,0,0};
    const struct ld_result *r;
    if(!f || index>=LS_COUNT)return -EINVAL;
    r=&f->result;
    if(f->index!=index || f->generation!=(uint64_t)index+1u || f->pts!=ls_predictions[index].pts ||
       memcmp(f->source_sha,ls_predictions[index].source_sha,65) ||
       (f->metadata_width!=1080u && f->metadata_width!=1088u) || f->metadata_height!=1920u ||
       r->state!=LT_RETIRED || r->error || r->cleanup_error || r->producer_release_error ||
       !r->fence_checked || r->fence_status!=1 || !r->pixel_match || !r->source_unchanged ||
       r->stage!=22 || r->submit_attempts!=1 || r->prime_imports!=1 || r->owned_allocations!=1 || r->target_mappings!=1 ||
       r->source_reads!=2 || r->packet_words!=1774 || r->bands!=120 || r->bytes_compared!=11408896 ||
       r->source_crc32!=ls_predictions[index].source_crc || r->target_crc32!=ls_predictions[index].target_crc ||
       r->target_mismatches || r->target_guard_mismatches || ld_validate(&r->source) ||
       r->model!=0x520 || r->revision!=0x5341 || r->product!=0x5202 || r->customer || r->eco ||
       r->core>=ETNA_MAX_PIPES || memcmp(r->features,features,sizeof(features)))return -EBADMSG;
    return 0;
}
int ls_run(const struct ls_ops *ops,struct ls_result *r)
{
    uint64_t now=0,deadline=0;uint32_t i,j;int e=0;
    if(!r || !ops || !ops->frame || !ops->finish || !ops->now)return -EINVAL;
    if(r->used)return -EALREADY;
    memset(r,0,sizeof(*r));r->used=1;
    e=ops->now(ops->user,&now);if(e)goto done;
    if(now>UINT64_MAX-30000000000ull){e=-EOVERFLOW;goto done;}
    r->started_ns=now;deadline=now+30000000000ull;
    for(i=0;i<LS_COUNT;++i){struct ls_record *f=&r->frames[i];const struct ld_result *d=&f->result;
        ++r->attempted;f->index=i;e=ops->frame(ops->user,i,f);
        /* The qualified inner transport returns RETIRED, FAILED, or
         * QUARANTINED. Inconsistent/in-flight reports cannot authorize teardown. */
        if((d->state!=LT_RETIRED && d->state!=LT_FAILED) || d->submit_attempts>1u ||
           (d->submit_attempts && (!d->fence_checked || d->fence_status!=1))){
            r->state=LT_QUARANTINED;r->error=e?e:-EPROTO;return r->error;
        }
        if(e)goto done;
        e=ls_record_validate(f,i);if(e)goto done;
        ++r->verified;r->bytes_compared+=d->bytes_compared;
        for(j=0;j<i;++j)if(r->frames[j].result.source.storage_device==d->source.storage_device &&
                           r->frames[j].result.source.storage_inode==d->source.storage_inode)break;
        if(j<i)++r->reused;else ++r->unique_storage;
        /* No next job before the preceding inner context retired its imports,
         * fence, target and producer lease. These clocks are outside GPU work. */
        e=ops->now(ops->user,&now);if(e)goto done;
        if(now<r->started_ns || (r->finished_ns && now<r->finished_ns)){e=-EPROTO;goto done;}
        r->finished_ns=now;
        if(now>=deadline){e=-ETIMEDOUT;goto done;}
    }
    if(!r->reused)e=-ENODATA; /* correct frames alone do not prove pool reuse */
done:
    r->error=e;r->finish_called=1;r->cleanup_error=ops->finish(ops->user,r->verified==LS_COUNT);
    if(!e && r->cleanup_error)e=r->cleanup_error;
    r->error=e;r->state=e?LT_FAILED:LT_RETIRED;return e;
}
