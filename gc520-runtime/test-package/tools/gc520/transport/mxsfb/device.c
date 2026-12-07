/* SPDX-License-Identifier: MIT */
#include "mxsfb.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc,char **argv)
{
 struct lm_context *c;struct lm_result *r;int e;
 if(argc!=7 || strcmp(argv[1],"--device") || strcmp(argv[2],"/dev/dri/renderD128") || strcmp(argv[3],"--case") ||
    strcmp(argv[4],"mxsfb-nv12-ccw-ram") || strcmp(argv[5],"--timeout-ms") || strcmp(argv[6],"500")){
  fputs("One fixed RAM-only foreign destination job; separate watched session required.\n",stderr);return 2;}
 c=malloc(sizeof(*c));r=malloc(sizeof(*r));if(!c || !r){free(c);free(r);return 2;}
 lm_init(c,ld_linux_ops(),lm_linux_owner());e=lm_execute(c,r);
 if(lm_json(r,0)){fputs("Result output failed; stop.\n",stderr);e=-1;}
 if(c->gpu.state==LT_QUARANTINED){fputs("All exporter/importer resources retained until process exit; no retry/reuse/reset.\n",stderr);return 3;}
 free(c);free(r);return e?1:0;
}
