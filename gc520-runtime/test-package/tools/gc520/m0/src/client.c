/* SPDX-License-Identifier: MIT */
#include "mock.h"
#include <stdio.h>
#include <string.h>
int main(int argc,char **argv)
{
    if(argc==2 && !strcmp(argv[1],"--selftest"))return host_suite();
    if(argc==2 && !strcmp(argv[1],"--capabilities")){
        puts("{\"abi\":1,\"mode\":\"host-recording-only\",\"packet_families\":[\"clear\",\"copy\",\"premultiplied-over-opacity255\"],\"cpu_oracles\":[\"clear\",\"copy\",\"premultiplied-over\",\"rgb-rotation\",\"limited-nv12-601-709\",\"nearest-scale\"],\"device_transport\":false,\"gpu_qualified\":false}");
        return 0;
    }
    fputs("usage: le2d-host-check --selftest | --capabilities\nNo device/submit mode exists.\n",stderr);
    return 2;
}
