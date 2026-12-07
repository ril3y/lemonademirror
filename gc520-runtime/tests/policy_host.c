/* SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include "policy.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
static unsigned checks,reads;
#define CHECK(v) do{++checks;if(!(v)){fprintf(stderr,"FAIL %d %s\n",__LINE__,#v);exit(1);}}while(0)
struct fd_info {char path[180];int live,dir,read;};
static struct fd_info fdtab[32];
static int bad,root_user;
static const char marker[]="enabled\n";
static const char session[]="LUMENOS-GC520-SESSION-1\nuid=1000\npid=42\nstart_ticks=12345\n";
int __wrap_open(const char *,int,...);
int __wrap_openat(int,const char *,int,...);
int __wrap_close(int);
int __wrap_fstat(int,struct stat *);
ssize_t __wrap_pread(int,void *,size_t,off_t);
ssize_t __wrap_read(int,void *,size_t);
uid_t __wrap_getuid(void);
uid_t __wrap_geteuid(void);
static void reset(int fault){memset(fdtab,0,sizeof(fdtab));bad=fault;root_user=0;reads=0;}
static int allocate(const char *path,int flags)
{
 CHECK(flags&O_CLOEXEC);if(strcmp(path,"/") && !strstr(path,"/proc/"))CHECK(flags&O_NONBLOCK);
 if((bad==1 && strstr(path,"enable-player")) || (bad==7 && strstr(path,"enable-player"))){errno=bad==1?ENOENT:ELOOP;return -1;}
 if(bad==8 && !strcmp(path,"/run/lumenos")){errno=ENOTDIR;return -1;}
 for(int fd=3;fd<32;++fd)if(!fdtab[fd].live){fdtab[fd].live=1;fdtab[fd].dir=(flags&O_DIRECTORY)!=0;fdtab[fd].read=0;(void)snprintf(fdtab[fd].path,sizeof(fdtab[fd].path),"%s",path);return fd;}
 abort();
}
int __wrap_open(const char *path,int flags,...){CHECK(!strcmp(path,"/") || strstr(path,"/proc/") || !strcmp(path,"/media.h264"));if(strcmp(path,"/"))CHECK(flags&O_NOFOLLOW);return allocate(path,flags);}
int __wrap_openat(int parent,const char *name,int flags,...)
{char path[180];CHECK(parent>=3 && parent<32 && fdtab[parent].live && fdtab[parent].dir && (flags&O_NOFOLLOW));CHECK(!strchr(name,'/'));CHECK(snprintf(path,sizeof(path),"%s%s%s",fdtab[parent].path,!strcmp(fdtab[parent].path,"/")?"":"/",name)>0);return allocate(path,flags);}
int __wrap_close(int fd){CHECK(fd>=3 && fd<32 && fdtab[fd].live);fdtab[fd].live=0;return 0;}
int __wrap_fstat(int fd,struct stat *s)
{
 struct fd_info *f=&fdtab[fd];CHECK(fd>=3 && fd<32 && f->live);memset(s,0,sizeof(*s));s->st_uid=0;s->st_mode=(f->dir?S_IFDIR:S_IFREG)|0755;s->st_ino=(ino_t)fd;s->st_dev=1;
 if(strstr(f->path,"enable-player")){s->st_size=(off_t)(sizeof(marker)-1u);s->st_mode=S_IFREG|0644;if(bad==3)s->st_uid=1000;if(bad==4)s->st_mode=S_IFIFO|0644;if(bad==5)s->st_size=100;}
 else if(strstr(f->path,"/session")){s->st_size=(off_t)(sizeof(session)-1u);s->st_mode=S_IFREG|0644;}
 else if(strstr(f->path,"/proc/")){s->st_size=256;s->st_mode=S_IFREG|0444;}
 else if(!strcmp(f->path,"/media.h264")){s->st_size=1024;s->st_uid=1000;s->st_mode=S_IFREG|0644;if(bad==11)s->st_mode=S_IFIFO|0644;if(bad==12)s->st_size=65*1024*1024;}
 if(bad==2 && !strcmp(f->path,"/etc/lumenos"))s->st_mode|=0020;
 if(bad==6 && f->read)s->st_mtim.tv_sec=1;
 return 0;
}
ssize_t __wrap_pread(int fd,void *out,size_t n,off_t offset)
{const char *data=strstr(fdtab[fd].path,"enable-player")?marker:session;size_t bytes=strlen(data);CHECK(fdtab[fd].live && !fdtab[fd].dir && offset==0 && n>=bytes);++reads;fdtab[fd].read=1;memcpy(out,data,bytes);if(bad==9)((char *)out)[0]='X';return (ssize_t)bytes;}
ssize_t __wrap_read(int fd,void *out,size_t n)
{char s[512]="42 (weston ) name) S";size_t bytes;CHECK(fdtab[fd].live && strstr(fdtab[fd].path,"/proc/"));for(unsigned field=4;field<22;++field)strcat(s," 0");strcat(s,bad==10?" 54321\n":" 12345\n");bytes=strlen(s);CHECK(n>=bytes);memcpy(out,s,bytes);return (ssize_t)bytes;}
uid_t __wrap_getuid(void){return root_user?0u:1000u;}
uid_t __wrap_geteuid(void){return __wrap_getuid();}
static void no_fds(void){for(int fd=3;fd<32;++fd)CHECK(!fdtab[fd].live);}
int main(void)
{
 struct gp_session s;uint64_t ticks;char b[256];size_t n;
 CHECK(!gp_parse_session(session,sizeof(session)-1u,&s) && s.uid==1000 && s.pid==42 && s.start_ticks==12345);
 for(unsigned at=0;at<sizeof(session)-1u;++at){memcpy(b,session,sizeof(session));b[at]='\0';CHECK(gp_parse_session(b,sizeof(session)-1u,&s)!=0);}
 CHECK(gp_parse_session(session,sizeof(session),&s)!=0);CHECK(gp_parse_session("",0,&s)!=0);
 reset(0);CHECK(!gp_authorization(&s));no_fds();CHECK(reads==2);
 reset(0);CHECK(!gp_peer_generation(&s));no_fds(); /* /proc inode may be root-owned on a non-dumpable peer. */
 for(int fault=1;fault<=9;++fault){reset(fault);CHECK(gp_authorization(&s)!=0);if(fault<=5 || fault==7)CHECK(reads==0);no_fds();}
 reset(10);s=(struct gp_session){1000,42,12345};CHECK(gp_peer_generation(&s)==-ESTALE);no_fds();
 reset(0);root_user=1;CHECK(gp_authorization(&s)==-EPERM && reads==0);no_fds();
 reset(0);{int fd=gp_open_input("/media.h264");CHECK(fd>=3);CHECK(!__wrap_close(fd));}no_fds();
 for(int fault=11;fault<=12;++fault){reset(fault);CHECK(gp_open_input("/media.h264")<0);CHECK(reads==0);no_fds();}
 CHECK(gp_open_input("https://invalid/media")<0 && gp_open_input("relative")<0);
 (void)snprintf(b,sizeof(b),"42 (comm) S");for(unsigned field=4;field<22;++field)strcat(b," 0");strcat(b," 12345\n");n=strlen(b);CHECK(!gp_parse_proc_start(b,n,&ticks) && ticks==12345);
 b[n-2]='x';CHECK(gp_parse_proc_start(b,n,&ticks)!=0);
 printf("{\"pass\":true,\"assertions\":%u,\"device_execution\":false,\"filesystem_mocked\":true}\n",checks);return 0;
}
