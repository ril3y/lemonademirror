/* SPDX-License-Identifier: MIT */
/* Static executable: replace the environment BEFORE any dynamic loader runs.
 * Build only here. Running this launcher is a visible device operation. */
#include <unistd.h>
int main(int argc,char **argv)
{
 char *const command[]={"/usr/bin/timeout","--signal=TERM","--kill-after=8s","30s",
 "/home/mirror/gc520-native-visible-retire-trace/le2d-native-visible-device","--device","/dev/dri/renderD128",
 "--case","native-visible-once","--timeout-ms","500",(char *)0};
 char *const environment[]={"PATH=/usr/bin:/bin","LANG=C","LC_ALL=C",
 "XDG_RUNTIME_DIR=/run/user/1000","WAYLAND_DISPLAY=wayland-lumenos",(char *)0};
 (void)argv;if(argc!=1 || getuid()!=1000u || geteuid()!=1000u)return 2;
 execve(command[0],command,environment);return 127;
}
