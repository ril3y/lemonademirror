/* SPDX-License-Identifier: MIT */
#include "le2d_transport.h"
#include <stdio.h>
#include <string.h>
/* Compiled only; neither this binary nor its --help is run by offline checks. */
int main(int argc,char **argv)
{
    struct lt_context c;struct lt_result r;uint32_t kind=0,ms=500,i;int e;
    if(argc!=7 || strcmp(argv[1],"--device") || strcmp(argv[3],"--case") ||
       strcmp(argv[5],"--timeout-ms"))goto usage;
    if(!strcmp(argv[4],"clear"))kind=LE2D_CLEAR;
    if(!strcmp(argv[4],"copy"))kind=LE2D_COPY;
    if(!strcmp(argv[4],"over"))kind=LE2D_OVER;
    if(!strcmp(argv[6],"100"))ms=100;
    else if(!strcmp(argv[6],"500"))ms=500;
    else if(!strcmp(argv[6],"1000"))ms=1000;
    else goto usage;
    if(!kind)goto usage;
    lt_init(&c,lt_linux_ops());e=lt_execute(&c,argv[2],kind,ms,&r);
    printf("{\"case\":%u,\"core\":%u,\"state\":%u,\"error\":%d,\"cleanup_error\":%d,"
           "\"pixel_match\":%s,\"model\":%llu,\"revision\":%llu,\"product\":%llu,"
           "\"customer\":%llu,\"eco\":%llu,\"gpu_qualified\":false,\"scanout\":false,",
        kind,r.core,(unsigned)r.state,r.error,r.cleanup_error,r.pixel_match?"true":"false",
        (unsigned long long)r.model,(unsigned long long)r.revision,(unsigned long long)r.product,
        (unsigned long long)r.customer,(unsigned long long)r.eco);
    printf("\"bytes_compared\":%u,\"target_crc32\":%u,\"source_crc32\":%u,\"features\":[",r.bytes_compared,r.crc32[0],r.crc32[1]);
    for(i=0;i<13;++i)printf("%s%u",i?",":"",r.features[i]);
    puts("]}");
    if(c.state==LT_QUARANTINED){
        fputs("INDETERMINATE: no retries/reuse; process exit releases OS references, not GPU cancellation.\n",stderr);return 3;}
    return e?1:0;
usage:
    fputs("PROTOTYPE; separate watched authorization required.\nUsage: le2d-ram-device --device /dev/dri/renderD128 --case clear|copy|over --timeout-ms 100|500|1000\n",stderr);
    return 2;
}
