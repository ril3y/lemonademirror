/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include "visible.h"
int previous_native_host_main(void);
#define main previous_native_host_main
#include "../native-decoded/host.c"
#undef main
int main(void)
{
 struct fake f;struct lx_context *c=malloc(sizeof(*c));struct lx_result *r=malloc(sizeof(*r));
 uint8_t *target=malloc(LM_TARGET_BYTES),*source=malloc(LD_PACKED_BYTES),*before=malloc(LD_PACKED_BYTES),*after=malloc(LD_PACKED_BYTES),*expected=malloc(LM_TARGET_BYTES);unsigned calls;
 struct lv_gates gates={31,1,1920,1080,60000,1,1,1,1080,1920,1,1,1,1,1,LV_PARENT_PID,1000,1};
 CHECK(c && r && target && source && before && after && expected);
 CHECK(fread(source,1,LD_PACKED_BYTES,stdin)==LD_PACKED_BYTES && fgetc(stdin)==EOF);
 CHECK(!lv_preflight(&gates));
 for(unsigned field=0;field<18;++field){struct lv_gates bad_g=gates;uint32_t *v[]={&bad_g.globals,&bad_g.outputs,&bad_g.width,&bad_g.height,&bad_g.refresh,&bad_g.scale,&bad_g.transform,&bad_g.configured,&bad_g.config_width,&bad_g.config_height,&bad_g.fullscreen,&bad_g.name_ok,&bad_g.linear_xrgb,&bad_g.clock_seen,&bad_g.clock_id,&bad_g.peer_pid,&bad_g.peer_uid,&bad_g.seats};*v[field]^=2u;CHECK(lv_preflight(&bad_g)!=0);}
 setup(&f,c,r,target,source,before,after,expected);CHECK(!lv_render_held(c,r));calls=f.calls;
 CHECK(!lv_render_valid(r) && r->state==LT_COMPLETED && r->stage==15);
 CHECK(f.source_live && f.source_import && f.target_import && f.render_live && f.owner_live && f.export_live && f.fence_live);
 CHECK(!f.releases && !f.owner_closes && !f.owner_unmaps && !f.destroys && !c->release_called && !c->target.gpu.cleanup_called);
 CHECK(lv_render_held(c,r)==-EALREADY && f.calls==calls);
 for(int held=0;held<2;++held)for(int commit=0;commit<2;++commit)for(int release_bit=0;release_bit<2;++release_bit)for(int ack=0;ack<2;++ack)for(int role_ack=0;role_ack<2;++role_ack){
  struct lv_lease l={held,commit,release_bit,ack,role_ack};CHECK(lv_release_allowed(&l)==(held && (!commit || (release_bit && ack && role_ack))));}
 {struct lx_result bad_r=*r;bad_r.state=LT_QUARANTINED;CHECK(lv_render_valid(&bad_r)!=0);bad_r=*r;bad_r.owner.view[0].crc32^=1;CHECK(lv_render_valid(&bad_r)!=0);}
 CHECK(!lx_cleanup(c) && f.releases==1 && f.destroys==1 && f.owner_unmaps==1 && !f.source_live && !f.bad);
 for(unsigned at=1;at<=calls;++at){unsigned n;
  setup(&f,c,r,target,source,before,after,expected);f.fail_at=at;
  CHECK(lv_render_held(c,r)!=0 && f.hit && r->state!=LT_COMPLETED && f.submits<=1);
  if(r->state==LT_QUARANTINED){CHECK(!f.owner_unmaps && !f.owner_closes && !f.releases && f.source_live && f.target_import && f.source_import);
   n=f.calls;CHECK(lx_cleanup(c)==-EBUSY && f.calls==n);}
  n=f.calls;CHECK(lv_render_held(c,r)==-EALREADY && f.calls==n);
 }
 printf("{\"pass\":true,\"assertions\":%u,\"render_callback_ordinals\":%u,\"device_execution\":false,\"Wayland_execution\":false}\n",checks,calls);
 free(c);free(r);free(target);free(source);free(before);free(after);free(expected);return 0;
}
