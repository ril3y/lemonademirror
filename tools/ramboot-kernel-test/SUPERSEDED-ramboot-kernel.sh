#!/bin/sh
# Run as root on snowcrash with the Mirror in SDP (PROG) mode:  sudo ./ramboot-kernel.sh
# Loads everything to RAM and jumps; the Mirror then boots OUR kernel. Success is checked
# from zeus over SSH (uname -r = 6.18.60-lumenos-cma256). Power-cycle returns to the old system.
set -eu
DIR="$(cd "$(dirname "$0")" && pwd)"; cd "$DIR"
sha256sum -c MANIFEST.sha256
grep -q 'bootcmd=setenv bootargs' u-boot.bin || { echo "wrong u-boot.bin"; exit 1; }
timeout 300 uuu ramboot-kernel.uuu || true
echo ">>> uuu finished (it may idle after the jump). Watch the Mirror; check via SSH in ~60s."
