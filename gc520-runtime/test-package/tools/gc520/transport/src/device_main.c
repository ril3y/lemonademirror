/* SPDX-License-Identifier: MIT */
#include "le2d_transport.h"
#include <stdio.h>
#include <string.h>
/* Compiled only; neither this binary nor its --help is run by offline checks. */
int main(int argc,char **argv)
{
    struct lt_context c;struct lt_result r;uint32_t kind=0,ms=500;int e;
    char json[LT_PRIME_RESULT_JSON_BYTES];
    if(argc!=7 || strcmp(argv[1],"--device") || strcmp(argv[3],"--case") ||
       strcmp(argv[5],"--timeout-ms"))goto usage;
    if(!strcmp(argv[4],"rotate-ccw-owned"))kind=LT_CASE_ROTATE_CCW_OWNED;
    if(!strcmp(argv[4],"clear"))kind=LE2D_CLEAR;
    if(!strcmp(argv[4],"copy"))kind=LE2D_COPY;
    if(!strcmp(argv[4],"over"))kind=LE2D_OVER;
    if(!strcmp(argv[4],"over-matrix"))kind=LT_CASE_OVER_MATRIX;
    if(!strcmp(argv[4],"over-alpha-matrix"))kind=LT_CASE_OVER_ALPHA_MATRIX;
    if(!strcmp(argv[4],"prime-copy-source"))kind=LT_CASE_PRIME_COPY_SOURCE;
    if(!strcmp(argv[4],"prime-copy-destination"))kind=LT_CASE_PRIME_COPY_DESTINATION;
    if(!strcmp(argv[4],"v4l2-copy-source"))kind=LT_CASE_V4L2_COPY_SOURCE;
    if(!strcmp(argv[6],"100"))ms=100;
    else if(!strcmp(argv[6],"500"))ms=500;
    else if(!strcmp(argv[6],"1000"))ms=1000;
    else goto usage;
    if(!kind)goto usage;
    lt_init(&c,lt_linux_ops());
    if(kind==LT_CASE_PRIME_COPY_SOURCE)e=lt_execute_prime_copy_source(&c,argv[2],ms,&r);
    else if(kind==LT_CASE_PRIME_COPY_DESTINATION)e=lt_execute_prime_copy_destination(&c,argv[2],ms,&r);
    else if(kind==LT_CASE_V4L2_COPY_SOURCE)e=lt_execute_v4l2_copy_source(&c,argv[2],ms,&r);
    else e=lt_execute(&c,argv[2],kind,ms,&r);
    if((kind==LT_CASE_PRIME_COPY_SOURCE || kind==LT_CASE_PRIME_COPY_DESTINATION || kind==LT_CASE_V4L2_COPY_SOURCE)?lt_prime_result_json(json,sizeof(json),&c,&r):lt_result_json(json,sizeof(json),kind,&r)){
        fputs("Diagnostic JSON serialization failed; stop, no retry.\n",stderr);
        return c.state==LT_QUARANTINED?3:2;
    }
    fputs(json,stdout);
    if(c.state==LT_QUARANTINED){
        fputs("INDETERMINATE: no retries/reuse; process exit releases OS references, not GPU cancellation.\n",stderr);return 3;}
    return e?1:0;
usage:
    fputs("PROTOTYPE; separate watched authorization required.\nUsage: le2d-ram-device --device /dev/dri/renderD128 --case rotate-ccw-owned|clear|copy|over|over-matrix|over-alpha-matrix|prime-copy-source|prime-copy-destination|v4l2-copy-source --timeout-ms 100|500|1000\n",stderr);
    return 2;
}
