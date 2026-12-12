#!/bin/bash
# Seamless loop: body = source[9.4, 32.8); its last 1.0 s cross-fades into source[8.4, 9.4),
# so the end flows into the start (source 9.4). Output 23.4 s, 1080x1920, 60 fps, SDR BT.601 limited.
set -euo pipefail
IN=$1; OUT=$2
TM="zscale=t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,tonemap=hable:desat=0,zscale=t=bt709:m=bt709:r=tv,format=yuv420p"
PREP="setpts=PTS-STARTPTS,fps=60,${TM},scale=1080:1920:flags=lanczos,setsar=1"
ffmpeg -v error -y -i "$IN" -filter_complex "\
[0:v]trim=start=9.4:end=32.8,${PREP}[body];\
[0:v]trim=start=8.4:end=9.4,${PREP}[head];\
[body][head]xfade=transition=fade:duration=1.0:offset=22.4,scale=out_color_matrix=bt601:out_range=tv,format=yuv420p,setparams=colorspace=smpte170m:color_primaries=smpte170m:color_trc=smpte170m:range=tv[v]" \
  -map "[v]" -an -c:v libx264 -preset slow -crf 19 -profile:v high -level:v 4.2 -g 60 -keyint_min 60 -sc_threshold 0 \
  -maxrate 20M -bufsize 30M -color_primaries smpte170m -color_trc smpte170m -colorspace smpte170m -color_range tv \
  -movflags +faststart -t 23.4 "$OUT"
