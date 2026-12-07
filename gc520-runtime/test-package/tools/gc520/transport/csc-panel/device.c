/* SPDX-License-Identifier: MIT */
#include "panel.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* Compile-only offline. This runner is NEVER launched by host checks/binfmt. */
int main(int argc,char **argv)
{
    struct lp_context *c;struct lp_result *r;struct lp_job *j;char out[LP_JSON_BYTES];int e,state;
    if(argc!=7 || strcmp(argv[1],"--device") || strcmp(argv[2],"/dev/dri/renderD128") ||
       strcmp(argv[3],"--case") || strcmp(argv[4],"nv12-601-ccw-panel") || strcmp(argv[5],"--timeout-ms") || strcmp(argv[6],"500")){
        fputs("Prototype, separate watched operator session required. Fixed case only.\n",stderr);return 2;}
    c=calloc(1,sizeof(*c));r=calloc(1,sizeof(*r));j=calloc(1,sizeof(*j));
    if(!c || !r || !j){free(c);free(r);free(j);fputs("Host allocation failed before device open.\n",stderr);return 2;}
    lp_init(c,lp_linux_ops());e=lp_execute(c,argv[2],500,j,r);state=(int)c->state;
    if(lp_json(out,sizeof(out),r)){fputs("Result serialization failed; stop, no retry.\n",stderr);e=2;}
    else if(fputs(out,stdout)==EOF || fflush(stdout)){fputs("Result output failed; stop.\n",stderr);e=2;}
    /* Metadata only. Real mappings/handles are not released here on quarantine.
     * Process-exit OS reference release is NOT GPU cancellation. */
    free(j);free(r);free(c);
    if(state==LT_QUARANTINED){fputs("INDETERMINATE: stop; no retry/reuse/reset.\n",stderr);return 3;}
    return e?1:0;
}
