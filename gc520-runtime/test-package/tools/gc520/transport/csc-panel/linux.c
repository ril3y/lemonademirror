/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include "panel.h"
#include "linux/sync_file.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>
#include <sys/time.h>
#include "linux/videodev2.h"
#include "linux/dma-buf.h"
_Static_assert(sizeof(off_t)==8,"64-bit mmap offsets required");
static int real_open(void *u,const char *path)
{
    const char *n;unsigned m=0;int fd;struct stat s;(void)u;
    if(!path || strcmp(path,"/dev/dri/renderD128"))return -EINVAL;
    n=path+16;if(!*n)return -EINVAL;
    for(;*n;++n){if(*n<'0'||*n>'9'||m>255u)return -EINVAL;m=m*10u+(unsigned)(*n-'0');}
    if(m<128u || m>255u)return -EINVAL;
    fd=open(path,O_RDWR|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return -errno;
    if(fstat(fd,&s) || !S_ISCHR(s.st_mode) || major(s.st_rdev)!=226u || minor(s.st_rdev)!=m){
        (void)close(fd);return -ENODEV;}
    return fd;
}
static int real_close(void *u,int fd)
{(void)u;return close(fd)?-errno:0;}
static int real_request(void *u,int fd,unsigned long op,void *a)
{
    (void)u;
    if(op!=DRM_IOCTL_VERSION && op!=DRM_IOCTL_ETNAVIV_GET_PARAM &&
       op!=DRM_IOCTL_ETNAVIV_GEM_NEW && op!=DRM_IOCTL_ETNAVIV_GEM_INFO &&
       op!=DRM_IOCTL_ETNAVIV_GEM_CPU_PREP && op!=DRM_IOCTL_ETNAVIV_GEM_CPU_FINI &&
       op!=DRM_IOCTL_ETNAVIV_GEM_SUBMIT && op!=DRM_IOCTL_GEM_CLOSE && op!=SYNC_IOC_FILE_INFO)return -ENOTSUP;
    return ioctl(fd,op,a)<0?-errno:0; /* no implicit SUBMIT retry */
}
static int real_map(void *u,int fd,uint64_t offset,size_t bytes,void **out)
{
    void *p;struct stat st;(void)u;*out=NULL;
    if(offset>(uint64_t)INT64_MAX-LP_BO_BYTES || bytes!=LP_BO_BYTES)return -EINVAL;
    if(fstat(fd,&st))return -errno;
    if(!S_ISCHR(st.st_mode) || major(st.st_rdev)!=226u || minor(st.st_rdev)!=128u)return -EINVAL;
    p=mmap(NULL,bytes,PROT_READ|PROT_WRITE,MAP_SHARED,fd,(off_t)offset);
    if(p==MAP_FAILED)return -errno;
    if(!p){int e=munmap(p,bytes);return e?-errno:-EFAULT;}
    *out=p;return 0;
}
static int real_unmap(void *u,void *p,size_t n)
{(void)u;if(!p || n!=LP_BO_BYTES)return -EINVAL;return munmap(p,n)?-errno:0;}
static int real_now(void *u,uint64_t *out)
{
    struct timespec t;(void)u;
    if(clock_gettime(CLOCK_MONOTONIC,&t))return -errno;
    if(t.tv_sec<0 || (uint64_t)t.tv_sec>(UINT64_MAX-999999999u)/1000000000u)return -EOVERFLOW;
    *out=(uint64_t)t.tv_sec*1000000000u+(uint64_t)t.tv_nsec;return 0;
}
static int real_wait(void *u,int fd,uint64_t deadline)
{
    for(;;){uint64_t now=0,delta;int ms,ret;struct pollfd p={fd,POLLIN,0};
        int e=real_now(u,&now);if(e)return e;
        if(now>=deadline)return -ETIMEDOUT;
        delta=deadline-now;delta=delta/1000000u+(delta%1000000u!=0);
        ms=delta>(uint64_t)INT_MAX?INT_MAX:(int)delta;
        ret=poll(&p,1,ms);
        if(ret<0){if(errno==EINTR)continue;return -errno;}
        if(!ret)continue;
        if(p.revents&(POLLERR|POLLHUP|POLLNVAL))return -EIO;
        if(p.revents&POLLIN)return 0;
        return -EPROTO;
    }
}
const struct lt_ops *lp_linux_ops(void)
{
    static const struct lt_ops ops={NULL,real_open,real_close,real_request,real_map,real_unmap,real_now,real_wait,NULL};
    return &ops;
}
