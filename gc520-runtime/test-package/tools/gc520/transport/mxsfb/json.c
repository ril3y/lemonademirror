/* SPDX-License-Identifier: MIT */
#include "mxsfb.h"
#include <stdio.h>
#include <inttypes.h>
int lm_json(const struct lm_result *r,int synthetic)
{
 int e;const struct ld_result *i;
 if(!r || (synthetic!=0 && synthetic!=1))return -1;
 i=&r->identity;
 e=printf("{\"case\":%u,\"synthetic\":%s,\"state\":%d,\"error\":%d,\"cleanup_error\":%d,\"stage\":%u,\"submit_attempts\":%u,"
 "\"source_allocations\":%u,\"source_mappings\":%u,\"owner_allocations\":%u,\"owner_mappings\":%u,"
 "\"prime_exports\":%u,\"prime_imports\":%u,\"write_start\":%u,\"write_end\":%u,\"read_start\":%u,\"read_end\":%u,"
 "\"fence_checked\":%s,\"fence_status\":%d,\"pixel_match\":%s,\"bytes_compared\":%u,\"packet_words\":%u,\"bands\":%u,"
 "\"allocation\":{\"width\":%u,\"height\":%u,\"bpp\":%u,\"pitch\":%u,\"logical_size\":%"PRIu64",\"flags\":%u},"
 "\"fd_bytes\":%"PRIu64",\"storage_device\":%"PRIu64",\"storage_inode\":%"PRIu64","
 "\"core\":%u,\"model\":%"PRIu64",\"revision\":%"PRIu64",\"product\":%"PRIu64",\"customer\":%"PRIu64",\"eco\":%"PRIu64",\"features\":[",
 LM_CASE,synthetic?"true":"false",r->state,r->error,r->cleanup_error,r->stage,r->submit_attempts,r->source_allocations,r->source_mappings,r->owner_allocations,r->owner_mappings,
 r->prime_exports,r->prime_imports,r->write_start,r->write_end,r->read_start,r->read_end,r->fence_checked?"true":"false",r->fence_status,
 r->pixel_match?"true":"false",r->bytes_compared,r->packet_words,r->bands,r->allocation.width,r->allocation.height,r->allocation.bpp,
 r->allocation.pitch,(uint64_t)r->allocation.size,r->allocation.flags,r->fd_bytes,r->storage_device,r->storage_inode,i->core,i->model,i->revision,i->product,i->customer,i->eco);
 if(e<0)return -1;
 for(unsigned n=0;n<13;++n)if(printf("%s%u",n?",":"",i->features[n])<0)return -1;
 if(fputs("],\"views\":[",stdout)==EOF)return -1;
 for(unsigned n=0;n<2;++n){const struct lp_view *v=&r->view[n];
  if(printf("%s{\"bytes\":%u,\"crc32\":%u,\"mismatches\":%u,\"guard_mismatches\":%u,\"match\":%s,\"fini_error\":%d,\"samples\":[",
    n?",":"",v->bytes,v->crc32,v->mismatches,v->guard_mismatches,v->match?"true":"false",v->fini_error)<0)return -1;
  for(unsigned j=0;j<v->sample_count;++j)if(printf("%s[%u,%u,%u]",j?",":"",v->samples[j].offset,v->samples[j].expected,v->samples[j].actual)<0)return -1;
  if(fputs("]}",stdout)==EOF)return -1;
 }
 if(printf("],\"owner_readback\":%s,",r->view[0].bytes==LM_TARGET_BYTES?"true":"false")<0)return -1;
 if(fputs("\"scope\":\"mxsfb-native-DMA-foreign-destination-RAM\",\"source_owned\":true,\"target_importer_mapped\":false,"
  "\"framebuffer_created\":false,\"display_control_requested\":false,\"scanout\":false,\"gpu_qualified\":false}\n",stdout)==EOF)return -1;
 return fflush(stdout)?-1:0;
}
