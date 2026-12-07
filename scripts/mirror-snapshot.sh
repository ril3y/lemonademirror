#!/usr/bin/env bash
# mirror-snapshot.sh — copy everything hand-made off a mirror before it is wiped.
#
#   scripts/mirror-snapshot.sh            take a snapshot of the code and configuration
#   scripts/mirror-snapshot.sh full       also take all of /etc and /root (device secrets; see below)
#   scripts/mirror-snapshot.sh verify DIR re-check a snapshot's archive against its checksum and list it
#
# Saves, as one archive plus a plain-text inventory:
#   /home/mirror (not .ssh, .cache)  /opt  /usr/local  /usr/src  the hand-made parts of /etc
#   (lumenos, systemd units, module config, weston, ALSA)  and any kernel modules outside the
#   stock tree (extra/, updates/: the patched v4l2loopback lives there if it was hand-built)
#   inventory: kernel, loaded modules, installed packages, unit files + enabled state,
#   python venv package lists, mounts, a checksum of every file in the archive.
#
# Environment: MIRROR=user@host (default mirror@192.168.1.196)
#              SNAPSHOT_ROOT (default /fast-pool/projects/lumenos-mirror-snapshots; outside the repo)
#
# The default snapshot leaves out credentials: no ssh keys, Wi-Fi passwords or password
# hashes. `full` adds all of /etc and /root, which DOES hold them. Either way the archive
# has camera frames saved by the debug probe. The snapshot directory is created mode 700;
# do not commit or share it. Needs passwordless sudo on the mirror. Read-only there.
set -euo pipefail

MIRROR="${MIRROR:-mirror@192.168.1.196}"
ROOT="${SNAPSHOT_ROOT:-/fast-pool/projects/lumenos-mirror-snapshots}"
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=6 "$MIRROR")

if [ "${1:-}" = verify ]; then
  dir="${2:?usage: verify DIR}"
  (cd "$dir" && sha256sum -c files.tar.gz.sha256)
  tar tzf "$dir/files.tar.gz" | wc -l | sed 's/$/ entries in the archive/'
  exit 0
fi

MODE="${1:-code}"
[ "$MODE" = code ] || [ "$MODE" = full ] || { sed -n '2,22p' "$0"; exit 2; }
host="$("${SSH[@]}" hostname)"
dir="$ROOT/$host-$MODE-$(date +%Y%m%d-%H%M%S)"
mkdir -p -m 700 "$ROOT"; mkdir -m 700 "$dir"

"${SSH[@]}" 'sudo -n sh -c "
  echo \"## taken\"; date -Is; echo \"## kernel\"; uname -a; cat /etc/os-release
  echo \"## cmdline\"; cat /proc/cmdline
  echo \"## mounts\"; df -hT; echo \"## lsmod\"; lsmod
  echo \"## packages\"; (dpkg-query -W 2>/dev/null || opkg list-installed 2>/dev/null || rpm -qa 2>/dev/null)
  echo \"## unit files\"; systemctl list-unit-files --no-pager
  echo \"## running units\"; systemctl list-units --no-pager --state=running
  echo \"## python venvs\"; for v in /opt/*/bin/pip; do echo \"# \$v\"; \$v freeze 2>/dev/null; done
  echo \"## out-of-tree modules\"; find /lib/modules -type f \\( -path \"*/extra/*\" -o -path \"*/updates/*\" \\) 2>/dev/null
  echo \"## v4l2loopback\"; modinfo v4l2loopback 2>/dev/null
  echo \"## backlight / camera\"; ls -l /sys/class/backlight /dev/video* 2>/dev/null
"' > "$dir/inventory.txt"

# Paths that exist only; tar reads as root so nothing is skipped for permissions.
if [ "$MODE" = full ]; then WANT='/home/mirror /root /opt /usr/local /etc /usr/src'; SKIP=''
else
  WANT='/home/mirror /opt /usr/local /usr/src /etc/lumenos /etc/systemd/system /etc/modprobe.d /etc/modules-load.d /etc/xdg /etc/asound.conf /etc/udev/rules.d /etc/tmpfiles.d /etc/default /etc/environment'
  SKIP='--exclude=.ssh --exclude=.cache --exclude=.gnupg --exclude=*.key --exclude=*.pem'
fi
"${SSH[@]}" 'sudo -n sh -c "
  paths=\"\"
  for p in '"$WANT"'; do [ -e \$p ] && paths=\"\$paths \$p\"; done
  for p in /lib/modules/*/extra /lib/modules/*/updates; do [ -e \$p ] && paths=\"\$paths \$p\"; done
  tar czf - '"$SKIP"' --one-file-system --ignore-failed-read --warning=no-file-changed \$paths 2>/dev/null
"' > "$dir/files.tar.gz" || [ -s "$dir/files.tar.gz" ]

gzip -t "$dir/files.tar.gz"
(cd "$dir" && sha256sum files.tar.gz > files.tar.gz.sha256)
tar tzvf "$dir/files.tar.gz" > "$dir/files.list"
echo "snapshot: $dir"
echo "  $(wc -l < "$dir/files.list") entries, $(du -h "$dir/files.tar.gz" | cut -f1) compressed"
echo "  inventory.txt  files.list  files.tar.gz(.sha256)"
