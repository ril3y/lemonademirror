/* SPDX-License-Identifier: MIT */
#include "decoded.h"
#include <errno.h>
#include <sys/ioctl.h>
static int request(void *u,int fd,unsigned long op,void *arg)
{
    if(op==DRM_IOCTL_PRIME_FD_TO_HANDLE)return ioctl(fd,op,arg)<0?-errno:0;
    return lp_linux_ops()->request(u,fd,op,arg);
}
const struct lt_ops *ld_linux_ops(void)
{
    static struct lt_ops ops;
    ops=*lp_linux_ops();ops.request=request;return &ops;
}
