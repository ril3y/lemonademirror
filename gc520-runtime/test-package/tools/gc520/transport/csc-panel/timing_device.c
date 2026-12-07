/* SPDX-License-Identifier: MIT */
#include "timing.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc,char **argv)
{
    struct lp_context *c;struct lp_job *j;struct lp_timing_result *r;char *json;int e,state;
    if(argc!=7 || strcmp(argv[1],"--device") || strcmp(argv[2],"/dev/dri/renderD128") || strcmp(argv[3],"--case") ||
       strcmp(argv[4],"nv12-601-ccw-panel-timing") || strcmp(argv[5],"--timeout-ms") || strcmp(argv[6],"500")){
        fputs("Fixed timing prototype; operator review/watched protocol required.\n",stderr);return 2;}
    c=calloc(1,sizeof(*c));j=calloc(1,sizeof(*j));r=calloc(1,sizeof(*r));json=malloc(LP_TIMING_JSON_BYTES);
    if(!c || !j || !r || !json){free(c);free(j);free(r);free(json);return 2;}
    lp_init(c,lp_linux_ops());e=lp_timing_execute(c,argv[2],500,j,r);state=(int)c->state;
    if(lp_timing_json(json,LP_TIMING_JSON_BYTES,r)){fputs("Serialization failed; stop.\n",stderr);e=2;}
    else if(fputs(json,stdout)==EOF || fflush(stdout)){fputs("Output failed; stop.\n",stderr);e=2;}
    free(c);free(j);free(r);free(json); /* Metadata only, not GPU leases. */
    if(state==LT_QUARANTINED){fputs("INDETERMINATE: stop, no retry/reuse/reset.\n",stderr);return 3;}
    return e?1:0;
}
