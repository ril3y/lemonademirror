/* SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include "policy.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static int decimal(const char *s,size_t n,uint64_t *out)
{uint64_t v=0;
 if(!n || (n>1 && s[0]=='0'))return -EINVAL;
 for(size_t i=0;i<n;++i){if(s[i]<'0'||s[i]>'9'||v>(UINT64_MAX-(uint64_t)(s[i]-'0'))/10u)return -EINVAL;
  v=v*10u+(uint64_t)(s[i]-'0');
  }*out=v;
 return 0;
 }
int gp_parse_session(const char *data,size_t n,struct gp_session *out)
{
 static const char head[]="LUMENOS-GC520-SESSION-1\nuid=1000\npid=";
 const char *at,*end;
 uint64_t pid,ticks;
 if(!data || !out || n<sizeof(head) || n>256u || memchr(data,0,n) || memcmp(data,head,sizeof(head)-1u))return -EINVAL;
 at=data+sizeof(head)-1u;
 end=memchr(at,'\n',n-(size_t)(at-data));
 if(!end || decimal(at,(size_t)(end-at),&pid) || pid<=1u || pid>INT_MAX)return -EINVAL;
 at=end+1;
 if((size_t)(data+n-at)<13u || memcmp(at,"start_ticks=",12))return -EINVAL;
 at+=12;
 end=memchr(at,'\n',n-(size_t)(at-data));
 if(!end || end+1!=data+n || decimal(at,(size_t)(end-at),&ticks) || !ticks)return -EINVAL;
 *out=(struct gp_session){1000,(uint32_t)pid,ticks};
 return 0;
}
int gp_parse_proc_start(const char *data,size_t n,uint64_t *out)
{
 const char *at,*close=NULL;
 if(!data || !out || !n || n>4096u || memchr(data,0,n))return -EINVAL;
 for(size_t i=0;i<n;++i)if(data[i]==')')close=data+i;
 if(!close || close+2>=data+n || close[1]!=' ')return -EINVAL;
 at=close+2;
 for(unsigned field=3;field<=22;++field){const char *start;
  while(at<data+n && *at==' ')++at;
  start=at;
  while(at<data+n && *at!=' ' && *at!='\n')++at;
  if(start==at)return -EINVAL;
  if(field==22)return decimal(start,(size_t)(at-start),out);
 }
 return -EINVAL;
}
static int trusted_read(const char *path,char *data,size_t max,size_t *bytes)
{
 int fd=-1,parent=-1,e=0;
 struct stat st,after;
 char copy[160],*save=NULL,*part;
 ssize_t got;
 if(!path || path[0]!='/' || strlen(path)>=sizeof(copy))return -EINVAL;
 (void)snprintf(copy,sizeof(copy),"%s",path+1);
 parent=open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
 if(parent<0)return -errno;
 part=strtok_r(copy,"/",&save);
 while(part){char *next=strtok_r(NULL,"/",&save);
  fd=openat(parent,part,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC|(next?O_DIRECTORY:0));
  if(fd<0){e=-errno;
   break;
   }
  if(fstat(fd,&st) || st.st_uid!=0 || (st.st_mode&0022u) || (next?!S_ISDIR(st.st_mode):!S_ISREG(st.st_mode))){e=-EPERM;
   break;
   }
  (void)close(parent);
  parent=fd;
  fd=-1;
  if(!next){if(st.st_size<0 || (uint64_t)st.st_size>max){e=-EFBIG;
    break;
    }
   got=pread(parent,data,max+1u,0);
   if(got<0){e=-errno;
    break;
    }if((uint64_t)got!=(uint64_t)st.st_size){e=-ESTALE;
    break;
    }
   if(fstat(parent,&after) || st.st_dev!=after.st_dev || st.st_ino!=after.st_ino || st.st_size!=after.st_size || st.st_mtim.tv_sec!=after.st_mtim.tv_sec || st.st_mtim.tv_nsec!=after.st_mtim.tv_nsec){e=-ESTALE;
    break;
    }
   *bytes=(size_t)got;
  }part=next;
 }
 if(fd>=0)(void)close(fd);
 if(parent>=0)(void)close(parent);
 return e;
}
int gp_authorization(struct gp_session *out)
{
 char b[4097];
 size_t n=0;
 int e;
 if(getuid()!=1000u || geteuid()!=1000u)return -EPERM;
 e=trusted_read("/etc/lumenos/gc520/enable-player-prototype",b,32,&n);
 if(e)return e;
 if(n!=8u || memcmp(b,"enabled\n",8))return -EPERM;
 e=trusted_read("/run/lumenos/gc520/session",b,256,&n);
 if(e)return e;
 return gp_parse_session(b,n,out);
}
int gp_peer_generation(const struct gp_session *s)
{
 char path[64],b[4097];
 int fd,e=0;
 struct stat st;
 ssize_t n;
 uint64_t ticks;
 if(!s || s->uid!=1000 || s->pid<=1u)return -EINVAL;
 (void)snprintf(path,sizeof(path),"/proc/%u/stat",s->pid);
 fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
 if(fd<0)return -errno;
 n=read(fd,b,4097);
 if(fstat(fd,&st) || n<=0 || n>4096 || !S_ISREG(st.st_mode))e=-ESTALE;
 if(!e)e=gp_parse_proc_start(b,(size_t)n,&ticks);
 if(!e && ticks!=s->start_ticks)e=-ESTALE;
 (void)close(fd);
 return e;
}
int gp_open_input(const char *path)
{
 int fd;
 struct stat st;
 if(!path || path[0]!='/' || strstr(path,"://"))return -EINVAL;
 fd=open(path,O_RDONLY|O_CLOEXEC|O_NONBLOCK|O_NOFOLLOW);
 if(fd<0)return -errno;
 if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size<=0 || st.st_size>64*1024*1024){(void)close(fd);
  return -EINVAL;
  }return fd;
}
