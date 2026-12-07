/* SPDX-License-Identifier: MIT */
#include "csc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc,char **argv)
{
    struct lt_context *c;struct lt_result *r;char *json;int e,state;
    if(argc!=7 || strcmp(argv[1],"--device") || strcmp(argv[2],"/dev/dri/renderD128") ||
       strcmp(argv[3],"--case") || strcmp(argv[4],"nv12-601-unseen-prediction") || strcmp(argv[5],"--timeout-ms") || strcmp(argv[6],"500")){
        fputs("Fixed CSC smoke prototype; reviewed watched operator protocol required.\n",stderr);return 2;}
    c=calloc(1,sizeof(*c));r=calloc(1,sizeof(*r));json=malloc(LT_RESULT_JSON_BYTES);
    if(!c || !r || !json){free(c);free(r);free(json);return 2;}
    lt_init(c,lc_linux_ops());e=lc_execute(c,argv[2],500,r);state=(int)c->state;
    if(lt_result_json(json,LT_RESULT_JSON_BYTES,LC_CASE,r)){fputs("Serialization failed; stop.\n",stderr);e=2;}
    else if(fputs(json,stdout)==EOF || fflush(stdout)){fputs("Output failed; stop.\n",stderr);e=2;}
    free(c);free(r);free(json); /* metadata only; quarantine mappings retained until exit */
    if(state==LT_QUARANTINED){fputs("INDETERMINATE: stop, no retry/reuse/reset.\n",stderr);return 3;}
    return e?1:0;
}
