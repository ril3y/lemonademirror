/* SPDX-License-Identifier: MIT */
/* Static executable: replace the environment BEFORE any dynamic loader runs.
 * Build only here. Running this launcher is a visible device operation. */
#include <unistd.h>
int main(int argc,char **argv)
{
 char *const command[]={"/usr/bin/timeout","--signal=TERM","--kill-after=10s","100s",
 "/home/mirror/gc520-visible-stream-readback/le2d-visible-stream-33-device","--device","/dev/dri/renderD128",
 "--case","visible-stream-correctness-33","--timeout-ms","500",(char *)0};
 char *const environment[]={"PATH=/usr/bin:/bin","LANG=C","LC_ALL=C",
 "XDG_RUNTIME_DIR=/run/user/1000","WAYLAND_DISPLAY=wayland-lumenos",
 "GST_DEBUG=v4l2codecs-allocator:6,v4l2codecs-decoder:6,v4l2codecs-h264dec:6","GST_DEBUG_NO_COLOR=1",(char *)0};
 (void)argv;if(argc!=1 || getuid()!=1000u || geteuid()!=1000u)return 2;
 execve(command[0],command,environment);return 127;
}
