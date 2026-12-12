#!/bin/bash
# Seamless ocean loop: source[9.4, 32.8) with its last 1.0 s cross-faded into source[8.4, 9.4).
# Same cut as ocean-loop-1080x1920-60.sh, but 720x1280 at 30 fps (smaller fallback copy), SDR BT.601 limited.
set -euo pipefail
IN=$1; OUT=$2
TM="zscale=t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,tonemap=hable:desat=0,zscale=t=bt709:m=bt709:r=tv,format=yuv420p"
PREP="setpts=PTS-STARTPTS,fps=30,${TM},scale=720:1280:flags=lanczos,setsar=1"
ffmpeg -v error -y -i "$IN" -filter_complex "\
[0:v]trim=start=9.4:end=32.8,${PREP}[body];\
[0:v]trim=start=8.4:end=9.4,${PREP}[head];\
[body][head]xfade=transition=fade:duration=1.0:offset=22.4,scale=out_color_matrix=bt601:out_range=tv,format=yuv420p,setparams=colorspace=smpte170m:color_primaries=smpte170m:color_trc=smpte170m:range=tv[v]" \
  -map "[v]" -an -c:v libx264 -preset slow -crf 19 -profile:v high -level:v 4.0 -g 30 -keyint_min 30 -sc_threshold 0 \
  -maxrate 8M -bufsize 12M -color_primaries smpte170m -color_trc smpte170m -colorspace smpte170m -color_range tv \
  -movflags +faststart -t 23.4 "$OUT"
