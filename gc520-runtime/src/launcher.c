/* SPDX-License-Identifier: MIT */
#include <unistd.h>
#include <string.h>
#define PREFIX "/opt/lumenos/gc520/0.1.0"
int main(int argc,char **argv)
{
 char *command[]={PREFIX "/libexec/lumenos-gc520-player","--file",NULL,NULL};
 char *const environment[]={"PATH=/usr/bin:/bin","LANG=C","LC_ALL=C","HOME=/home/mirror","USER=mirror","LOGNAME=mirror","XDG_RUNTIME_DIR=/run/user/1000","WAYLAND_DISPLAY=wayland-lumenos","LD_LIBRARY_PATH=" PREFIX "/lib",NULL};
 if(argc!=3 || strcmp(argv[1],"--file") || argv[2][0]!='/' || getuid()!=1000u || geteuid()!=1000u)return 2;
 command[2]=argv[2];
 execve(command[0],command,environment);
 return 127;
}
