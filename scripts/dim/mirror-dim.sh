#!/usr/bin/env bash
# mirror-dim.sh — turn motion-gated dimming on or off on a DEVELOPMENT mirror, for real use
# (not the bounded test: see on-glass-test.sh for that).
#
#   scripts/dim/mirror-dim.sh on        start the camera presence feeder + dimmer
#   scripts/dim/mirror-dim.sh off       stop both, restore full brightness, remove the markers
#   scripts/dim/mirror-dim.sh status    unit state, dimmer log, last motion, measured backlight
#   scripts/dim/mirror-dim.sh night 22:00 08:00 [dim|dark]
#                                       night mode between those local times. dim (default): motion
#                                       lights it only to QUIET_PCT (dim.conf, 5%), never full, and it
#                                       still powers off when idle. dark: stays off whatever moves.
#   scripts/dim/mirror-dim.sh night off turn night mode off
#
# Environment:
#   MIRROR=user@host  default mirror@192.168.1.196 (needs passwordless sudo)
#   IDLE=1800         seconds without motion before the backlight powers OFF (the dim cue
#                     starts PREDIM_LEAD seconds earlier; dim.conf, default 10)
#   QUIET_IDLE=300    seconds without motion before it drops to the quiet level (0 = no such step)
#   BOOT=0            1 = also enable both units at boot
#
# One quiet level (QUIET_PCT) serves three causes: the night window, a dark room (the feeder's
# room-light reading; `status` prints it as "ambient"/"dark"), and QUIET_IDLE without motion.
#
# `on` installs the repo's two unit files, creates the /etc/lumenos/sensors/enable-* markers
# the units are gated on, and sets idleSleepSec in /etc/lumenos/settings.json (other keys in
# that file are kept). The dimmer and feeder scripts themselves must already be installed
# (scripts/dim/on-glass-test.sh install). The camera feeder and its 3% threshold are
# provisional. Fail-safe is unchanged: a dead feeder means FULL brightness.
set -euo pipefail

MIRROR="${MIRROR:-mirror@192.168.1.196}"
IDLE="${IDLE:-1800}"
QUIET_IDLE="${QUIET_IDLE:-300}"
BOOT="${BOOT:-0}"
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=6 "$MIRROR")
UNITS='lumenos-presence-cam.service lumenos-dim.service'

status() {
  "${SSH[@]}" "systemctl is-active $UNITS | paste -sd' '; systemctl is-enabled $UNITS 2>&1 | paste -sd' '
    cat /etc/lumenos/settings.json 2>/dev/null; echo
    sudo -n journalctl -u lumenos-dim.service -n 4 --no-pager -o cat
    sudo -n python3 -I -c 'import time; print(\"last motion\", round(time.time() - float(open(\"/run/lumenos/presence\").read()), 1), \"s ago\")' 2>/dev/null || echo 'no presence file'
    echo \"backlight brightness=\$(cat /sys/class/backlight/backlight/brightness) bl_power=\$(cat /sys/class/backlight/backlight/bl_power)\"
    cat /run/lumenos/presence-score.json 2>/dev/null; echo"
}

case "${1:-}" in
  on)
    [[ "$IDLE" =~ ^[0-9]+$ ]] && [ "$IDLE" -ge 1 ] && [ "$IDLE" -le 86400 ] || { echo "IDLE must be 1..86400"; exit 2; }
    [[ "$QUIET_IDLE" =~ ^[0-9]+$ ]] && [ "$QUIET_IDLE" -le 86400 ] || { echo "QUIET_IDLE must be 0..86400"; exit 2; }
    scp -q -O "$REPO/services/lumenos-dim/lumenos-dim.service" "$REPO/services/lumenos-dim/lumenos-presence-cam.service" "$MIRROR:/tmp/"
    "${SSH[@]}" "sudo -n sh -ec '
      test -x /opt/lumenos/dim/lumenos-dim.py && test -x /opt/lumenos/dim/lumenos-presence-cam.py
      install -m0644 /tmp/lumenos-dim.service /tmp/lumenos-presence-cam.service /etc/systemd/system/
      install -d -m0755 /etc/lumenos/sensors
      touch /etc/lumenos/sensors/enable-presence-cam-prototype /etc/lumenos/sensors/enable-dim-prototype
      python3 -I - <<PY
import json, os
path = \"/etc/lumenos/settings.json\"
try: data = json.load(open(path))
except (OSError, ValueError): data = {}
data[\"idleSleepSec\"] = $IDLE
data[\"quietIdleSec\"] = $QUIET_IDLE
with open(path + \".new\", \"w\") as f: json.dump(data, f)
os.chmod(path + \".new\", 0o644); os.replace(path + \".new\", path)
PY
      systemctl daemon-reload
      systemctl restart lumenos-presence-cam.service
      sleep 3
      systemctl restart lumenos-dim.service
      if [ $BOOT = 1 ]; then systemctl enable $UNITS; fi
    '"
    sleep 3; status
    ;;
  off)
    "${SSH[@]}" "sudo -n sh -c '
      systemctl disable --now $UNITS 2>/dev/null
      rm -f /etc/lumenos/sensors/enable-presence-cam-prototype /etc/lumenos/sensors/enable-dim-prototype
      python3 /opt/lumenos/dim/lumenos-dim.py --restore'"
    status
    ;;
  night)
    start="${2:?usage: night HH:MM HH:MM [dim|dark] | night off}"
    if [ "$start" = off ]; then quiet='{"enabled": False}'
    else
      end="${3:?usage: night HH:MM HH:MM [dim|dark]}"; style="${4:-dim}"
      [[ "$start" =~ ^([01][0-9]|2[0-3]):[0-5][0-9]$ && "$end" =~ ^([01][0-9]|2[0-3]):[0-5][0-9]$ ]] || { echo "times are HH:MM, 24-hour"; exit 2; }
      [ "$style" = dim ] || [ "$style" = dark ] || { echo "style is dim or dark"; exit 2; }
      quiet="{\"enabled\": True, \"start\": \"$start\", \"end\": \"$end\", \"allowManualWake\": False, \"nightClock\": $([ "$style" = dim ] && echo True || echo False)}"
    fi
    "${SSH[@]}" "sudo -n python3 -I - <<PY
import json, os
path = \"/etc/lumenos/settings.json\"
try: data = json.load(open(path))
except (OSError, ValueError): data = {}
data[\"quietHours\"] = $quiet
with open(path + \".new\", \"w\") as f: json.dump(data, f)
os.chmod(path + \".new\", 0o644); os.replace(path + \".new\", path)
PY"
    status
    ;;
  status) status ;;
  *) sed -n '2,25p' "$0"; exit 2 ;;
esac
