#!/usr/bin/env bash
# on-glass-test.sh — bounded, self-restoring live test of lumenos-dim with the
# real camera presence feeder on a DEVELOPMENT mirror. Someone should be watching
# the glass: the backlight really powers off during the run.
#
#   scripts/dim/on-glass-test.sh install        copy the repo's dimmer + feeder to /opt/lumenos/dim (root)
#   scripts/dim/on-glass-test.sh run            run the test (defaults below)
#   scripts/dim/on-glass-test.sh abort          stop the test units and restore the backlight now
#
# Environment:
#   MIRROR=user@host   default mirror@192.168.1.196 (needs passwordless sudo)
#   IDLE=20            seconds of no motion before OFF during the test (pre-dim cue starts PREDIM_LEAD earlier)
#   DURATION=75        seconds to observe before stopping and restoring
#   THRESHOLD=3        feeder motion threshold, percent of cells changed (provisional)
#
# What it does, and what it deliberately does not:
#   * starts TRANSIENT units (lumenos-presence-cam-onglass, lumenos-dim-onglass). It does not
#     create the /etc/lumenos/sensors/enable-* markers, enable anything at boot, or touch the
#     packaged units, so a reboot always returns to "dimming off".
#   * shortens the idle timeout through /etc/lumenos/settings.json (idleSleepSec), the one knob
#     the daemon, the UI state worker and the debug probe all re-read, so the glass, the overlay
#     countdown and the backlight agree. Refuses to run if that file already exists.
#   * both units carry RuntimeMaxSec, and the dimmer unit restores FULL and removes the test
#     settings file in ExecStopPost, so a dropped SSH session cannot strand the panel dark.
#   * prints one line per second and a verdict. Start the debug overlay first
#     (scripts/debug/mirror-debug.sh on) to watch the same thing on the mirror.
set -euo pipefail

MIRROR="${MIRROR:-mirror@192.168.1.196}"
IDLE="${IDLE:-20}"
DURATION="${DURATION:-75}"
THRESHOLD="${THRESHOLD:-3}"
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=6 "$MIRROR")
DIM=/opt/lumenos/dim

cleanup_remote='
systemctl stop lumenos-dim-onglass.service lumenos-presence-cam-onglass.service 2>/dev/null || true
systemctl reset-failed lumenos-dim-onglass.service lumenos-presence-cam-onglass.service 2>/dev/null || true
[ -f /run/lumenos/onglass-settings ] && rm -f /etc/lumenos/settings.json /run/lumenos/onglass-settings
/usr/bin/python3 /opt/lumenos/dim/lumenos-dim.py --restore
rm -f /run/lumenos/presence /run/lumenos/presence-health /run/lumenos/presence-score.json
B=/sys/class/backlight/backlight
echo "after cleanup: brightness=$(cat $B/brightness) bl_power=$(cat $B/bl_power) settings=$([ -e /etc/lumenos/settings.json ] && echo present || echo absent)"
'

case "${1:-}" in
  install)
    stamp="$(date +%Y%m%d-%H%M%S)"
    scp -q -O "$REPO/services/lumenos-dim/lumenos-dim.py" "$REPO/services/lumenos-dim/lumenos-presence-cam.py" "$MIRROR:/tmp/"
    "${SSH[@]}" "sudo -n sh -c '
      set -e
      mkdir -p $DIM/backup-$stamp && cp -p $DIM/*.py $DIM/backup-$stamp/
      install -o root -g root -m0755 /tmp/lumenos-dim.py $DIM/lumenos-dim.py
      install -o root -g root -m0755 /tmp/lumenos-presence-cam.py $DIM/lumenos-presence-cam.py
      rm -f /tmp/lumenos-dim.py /tmp/lumenos-presence-cam.py
      sha256sum $DIM/*.py'"
    (cd "$REPO/services/lumenos-dim" && sha256sum lumenos-dim.py lumenos-presence-cam.py)
    echo "installed; previous copies in $DIM/backup-$stamp"
    ;;
  abort)
    "${SSH[@]}" "sudo -n sh -c '$cleanup_remote'"
    ;;
  run)
    max=$((DURATION + 45))
    trap '"${SSH[@]}" "sudo -n sh -c '"'"'$cleanup_remote'"'"'" || echo "CLEANUP FAILED - run: $0 abort"' EXIT
    "${SSH[@]}" "sudo -n sh -c '
      set -e
      for u in lumenos-dim lumenos-presence-cam lumenos-dim-onglass lumenos-presence-cam-onglass; do
        [ \"\$(systemctl is-active \$u.service)\" = active ] && { echo \"refusing: \$u is already active\"; exit 3; }
      done
      [ -e /etc/lumenos/settings.json ] && { echo \"refusing: /etc/lumenos/settings.json already exists\"; exit 3; }
      [ -e /run/lumenos/presence ] && { echo \"refusing: another presence writer left /run/lumenos/presence\"; exit 3; }
      systemctl is-active --quiet camhub.service || { echo \"refusing: camhub is not running\"; exit 3; }
      printf \"{\\\"idleSleepSec\\\":%s}\\n\" $IDLE > /etc/lumenos/settings.json; chmod 0644 /etc/lumenos/settings.json
      touch /run/lumenos/onglass-settings
      systemd-run --quiet --collect --unit lumenos-presence-cam-onglass -p RuntimeMaxSec=$max -p Nice=5 \
        --setenv=THRESHOLD=$THRESHOLD /usr/bin/python3 $DIM/lumenos-presence-cam.py
      sleep 3
      systemd-run --quiet --collect --unit lumenos-dim-onglass -p RuntimeMaxSec=$max \
        -p \"ExecStopPost=/usr/bin/python3 $DIM/lumenos-dim.py --restore\" \
        -p \"ExecStopPost=/bin/rm -f /etc/lumenos/settings.json /run/lumenos/onglass-settings\" \
        --setenv=LUMENOS_DIM_CONF=/etc/lumenos/dim.conf /usr/bin/python3 $DIM/lumenos-dim.py
      echo started: idle=${IDLE}s duration=${DURATION}s feeder-threshold=${THRESHOLD}% safety-stop=${max}s'"
    "${SSH[@]}" "python3 -I - $DURATION" <<'PY'
import json, sys, time
B = '/sys/class/backlight/backlight/'
def num(path):
    try: return float(open(path).read().strip())
    except (OSError, ValueError): return None
def obj(path):
    try: return json.load(open(path))
    except (OSError, ValueError): return {}
duration = float(sys.argv[1]); start = time.monotonic()
seen = {'predim': False, 'off': False, 'wake_after_off': False}
peak = 0.0; still = []; was_off = False
while time.monotonic() - start < duration:
    now = time.time(); bright, power = num(B + 'brightness'), num(B + 'bl_power')
    last, score, ui = num('/run/lumenos/presence'), obj('/run/lumenos/presence-score.json'), obj('/run/lumenos/ui/state.json')
    lit = bool(bright) and power == 0
    if lit and 0 < bright < 100: seen['predim'] = True
    if bright == 0 and power == 4: seen['off'] = True; was_off = True
    if was_off and lit: seen['wake_after_off'] = True; was_off = False
    value = score.get('score')
    if value is not None:
        peak = max(peak, value)
        if not score.get('motion'): still.append(value)
    print(f"t={time.monotonic()-start:5.1f}s backlight={'--' if bright is None else int(bright):>3} "
          f"power={'on ' if power == 0 else 'OFF'} feeder={value if value is not None else '--':>5}% "
          f"{'MOTION' if score.get('motion') else '      '} idle={'--' if last is None else round(now-last):>3}s "
          f"ui={ui.get('backlightMode','?')}/{'awake' if ui.get('awake') else 'asleep'}/{ui.get('presenceStatus','?')}", flush=True)
    time.sleep(1)
still.sort()
print('--- verdict')
print('pre-dim cue seen      :', 'YES' if seen['predim'] else 'no')
print('backlight powered OFF :', 'YES' if seen['off'] else 'no')
print('woke after OFF        :', 'YES' if seen['wake_after_off'] else 'no (nobody moved in view, or the feeder missed it)')
print(f"feeder score          : peak {peak}%  still-frame median {still[len(still)//2] if still else '--'}%  still max {still[-1] if still else '--'}%")
PY
    ;;
  *)
    sed -n '2,12p' "$0"; exit 2 ;;
esac
