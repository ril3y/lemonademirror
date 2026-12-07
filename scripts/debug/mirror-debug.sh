#!/usr/bin/env bash
# mirror-debug.sh — drive the on-glass debug mode on a DEVELOPMENT mirror over SSH.
#
#   scripts/debug/mirror-debug.sh deploy        copy probe + overlay UI files (backs up what it replaces)
#   scripts/debug/mirror-debug.sh on            start the probe and show the overlay on the glass
#   scripts/debug/mirror-debug.sh off           stop the probe (overlay disappears; kiosk keeps debug=1 URL)
#   scripts/debug/mirror-debug.sh ui-normal     relaunch the kiosk browser without debug=1
#   scripts/debug/mirror-debug.sh reload        relaunch the kiosk browser on the debug URL (after a deploy)
#   scripts/debug/mirror-debug.sh status        probe/unit state + a scalar summary of the live snapshot
#   scripts/debug/mirror-debug.sh watch [secs]  print the scalar summary once a second (default 30 s)
#   scripts/debug/mirror-debug.sh frame OUT.png save the current preview frame on this host
#   scripts/debug/mirror-debug.sh wizard FILE   run a wizard script on the glass, wait, print + fetch results
#   scripts/debug/mirror-debug.sh wizard-cancel stop the running wizard
#   scripts/debug/mirror-debug.sh captures      fetch the frames saved at each detection (new ones only)
#   scripts/debug/mirror-debug.sh captures-clear delete the saved detection frames on the mirror
#   scripts/debug/mirror-debug.sh label         fetch captures, then serve the labelling page (prints its URL)
#
# Environment: MIRROR=user@host (default mirror@192.168.1.196); PROBE_ARGS="--rotate 270 ..."
# CAPTURES_OUT (default ~/.local/state/lumenos/captures): where fetched captures and labels.json live.
#
# Scope: this targets the hand-deployed dev layout (~/lumenos served by python
# http.server, cog started on the wayland-lumenos socket). It needs no root and
# changes no system unit, sensor marker, presence file or backlight. It is not
# part of the packaged image; see docs/debug-mode.md.
set -euo pipefail

MIRROR="${MIRROR:-mirror@192.168.1.196}"
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
REMOTE_ROOT='lumenos'                       # relative to the mirror user's home
UI="$REMOTE_ROOT/ui/lumenos-ui"
CAPTURES='.local/state/lumenos/captures'    # relative to the mirror user's home; not under the served UI root
BASE_URL='http://127.0.0.1:8080/ui/lumenos-ui/?kiosk=1'
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=6 "$MIRROR")

remote() { "${SSH[@]}" "export XDG_RUNTIME_DIR=/run/user/\$(id -u); $*"; }

summary_py='
import json,sys,time
try: d=json.load(open("/run/lumenos/ui/debug.json"))
except Exception as e: print("no live snapshot:",e); sys.exit(0)
c,m,p,b,pr=d["camera"],d["motion"],d["policy"],d["backlight"] or {},d["presence"]
print(time.strftime("%H:%M:%S",time.localtime(d["ts"])),
 "cam", "ok" if c["ok"] else "DOWN", "source", c.get("sourceFps"), "fps analysed", c["fps"], "luma", c["luma"],
 "| changed", m["changedPct"], "% (10s max", m["recentMax"], "med", m["recentMedian"], ") meanAbs", m["meanAbs"],
 "| policy", p.get("mode"), p.get("status"), "idle", p.get("presenceAge"), "offIn", p.get("offIn"),
 "| bl", b.get("brightness"), "pwr", b.get("bl_power"),
 "| feeder motion", pr["lastMotionAge"], "hb", pr["heartbeatAge"])
'

relaunch_cog() {   # $1 = URL
  remote "
    pkill -u \$(id -u) -x cog 2>/dev/null || true
    systemctl --user stop lumenos-cog-dev.service 2>/dev/null || true
    systemctl --user reset-failed lumenos-cog-dev.service 2>/dev/null || true
    sleep 1
    systemd-run --user --quiet --collect --unit lumenos-cog-dev \
      --setenv=WAYLAND_DISPLAY=wayland-lumenos --setenv=TZ=America/New_York \
      /usr/bin/setpriv --inh-caps=-all --ambient-caps=-all /usr/bin/cog -P wl --set-permissions=all '$1'
    sleep 2; systemctl --user is-active lumenos-cog-dev.service"
}

case "${1:-}" in
  deploy)
    stamp="$(date +%Y%m%d-%H%M%S)"
    remote "set -e; mkdir -p $REMOTE_ROOT/debug $REMOTE_ROOT/backup-$stamp
      for f in app.js gestures.js debug.js; do [ -f $UI/\$f ] && cp -p $UI/\$f $REMOTE_ROOT/backup-$stamp/ || true; done
      ln -sfn /run/lumenos/ui/debug.json $UI/debug.json"
    scp -q -O "$REPO/services/lumenos-debug/lumenos-debug-probe.py" "$MIRROR:$REMOTE_ROOT/debug/"
    scp -q -O "$REPO/ui/lumenos-ui/app.js" "$REPO/ui/lumenos-ui/gestures.js" "$REPO/ui/lumenos-ui/debug.js" "$MIRROR:$UI/"
    remote "cd $UI && sha256sum app.js gestures.js debug.js ../../debug/lumenos-debug-probe.py"
    echo "deployed; replaced files are in ~/$REMOTE_ROOT/backup-$stamp"
    ;;
  on)
    remote "
      systemctl --user stop lumenos-debug-probe.service 2>/dev/null || true
      systemctl --user reset-failed lumenos-debug-probe.service 2>/dev/null || true
      systemd-run --user --quiet --collect --unit lumenos-debug-probe \
        /usr/bin/python3 -I \$HOME/$REMOTE_ROOT/debug/lumenos-debug-probe.py ${PROBE_ARGS:-}
      sleep 2; systemctl --user is-active lumenos-debug-probe.service"
    if ! remote "pgrep -u \$(id -u) -a -x cog | grep -q 'debug=1'"; then
      echo "kiosk browser is not on the debug URL; relaunching it"
      relaunch_cog "$BASE_URL&debug=1"
    fi
    ;;
  off)
    remote "systemctl --user stop lumenos-debug-probe.service 2>/dev/null || true; ls /run/lumenos/ui/"
    ;;
  ui-normal)
    relaunch_cog "$BASE_URL"
    ;;
  reload)
    relaunch_cog "$BASE_URL&debug=1"
    ;;
  status)
    remote "systemctl --user is-active lumenos-debug-probe.service lumenos-cog-dev.service 2>&1 | paste -sd' '
      pgrep -u \$(id -u) -a -x cog | cut -c1-160
      journalctl --user -u lumenos-debug-probe -n 12 --no-pager -o cat 2>/dev/null
      python3 -I -c '$summary_py'"
    ;;
  watch)
    remote "for i in \$(seq 1 ${2:-30}); do python3 -I -c '$summary_py'; sleep 1; done"
    ;;
  frame)
    out="${2:?usage: frame OUT.png}"
    remote "python3 -I -c '
import json,base64,sys,zlib,struct
d=json.load(open(\"/run/lumenos/ui/debug.json\")); c=d[\"camera\"]; raw=base64.b64decode(d[\"frame\"]); w,h=c[\"w\"],c[\"h\"]
rows=b\"\".join(b\"\\0\"+raw[y*w:(y+1)*w] for y in range(h))
def chunk(t,b): return struct.pack(\">I\",len(b))+t+b+struct.pack(\">I\",zlib.crc32(t+b))
sys.stdout.buffer.write(b\"\\x89PNG\\r\\n\\x1a\\n\"+chunk(b\"IHDR\",struct.pack(\">IIBBBBB\",w,h,8,0,0,0,0))+chunk(b\"IDAT\",zlib.compress(rows))+chunk(b\"IEND\",b\"\"))
'" > "$out"
    echo "saved $out"
    ;;
  wizard)
    file="${2:?usage: wizard FILE.json}"
    out="${WIZARD_OUT:-${XDG_STATE_HOME:-$HOME/.local/state}/lumenos/wizard-results}"   # outside the repo: may hold images
    # Validate with the probe's own loader before anything is sent.
    read -r ident total budget patience < <(python3 -I - "$REPO/services/lumenos-debug/lumenos-debug-probe.py" "$file" <<'PY'
import importlib.machinery, importlib.util, sys
loader = importlib.machinery.SourceFileLoader("probe", sys.argv[1])
spec = importlib.util.spec_from_loader("probe", loader); probe = importlib.util.module_from_spec(spec); loader.exec_module(probe)
w = probe.load_wizard(sys.argv[2])
print(w["id"], len(w["steps"]), int(sum(s["ready"] + s["seconds"] for s in w["steps"])),
      int(w["start"]["timeout"]) if w["start"]["on"] == "raise-hand" else 0)
PY
    )
    began="$(date +%s)"
    remote "mkdir -p $REMOTE_ROOT/debug/wizard/results"
    scp -q -O "$file" "$MIRROR:$REMOTE_ROOT/debug/wizard/request.json.part"
    remote "mv $REMOTE_ROOT/debug/wizard/request.json.part $REMOTE_ROOT/debug/wizard/request.json"
    if [ "$patience" -gt 0 ]; then
      echo "wizard '$ident' is on the glass and WAITING: raise a hand and hold it still to begin (gives up after ${patience}s)."
    fi
    echo "$total steps, about ${budget}s once started. Waiting for it to finish..."
    name="$(remote "
      for i in \$(seq 1 $((budget + patience + 30))); do
        python3 -I -c '
import json,sys
try: d=json.load(open(sys.argv[1]))
except Exception: sys.exit(1)
if d.get(\"id\")!=sys.argv[2] or d.get(\"started\",0)<float(sys.argv[3])-2: sys.exit(1)
print(d[\"file\"])' $REMOTE_ROOT/debug/wizard/latest.json $ident $began && exit 0
        sleep 1
      done; exit 4")" || { echo "wizard did not finish (is the probe running? scripts/debug/mirror-debug.sh status)"; exit 4; }
    mkdir -p "$out"
    scp -q -O "$MIRROR:$REMOTE_ROOT/debug/wizard/results/$name" "$out/"
    scp -q -O "$MIRROR:$REMOTE_ROOT/debug/wizard/results/$ident-*.png" "$out/" 2>/dev/null || true
    python3 -I - "$out/$name" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
print(f"DONE: {d['title']} - {d['completed']}/{d['total']} steps, {d['passed']} passed, {d['failed']} failed" + (" (CANCELLED)" if d["cancelled"] else ""))
for s in d["steps"]:
    mark = {True: "PASS", False: "FAIL", None: "----"}[s["ok"]]
    m = s["summary"]
    stat = lambda k: f"{m[k]['median']}/{m[k]['max']}" if k in m else "--"
    signals = ",".join(f"{x['dir']}@{x['t']}s" for x in s["signals"]) or "none"
    print(f"  {mark} {s['id']:<14} changed med/max {stat('changedPct'):>10}%  feeder {stat('feederScore'):>9}  armed {s['armed']}  signals {signals}"
          + (f"  snapshot {s['snapshot'].get('file', s['snapshot']['kind'])}" if s["snapshot"] else ""))
    for c in s["checks"]:
        if not c["ok"]: print(f"         failed: {c['label']} (got {c['got']})")
print("saved", sys.argv[1])
PY
    ;;
  wizard-cancel)
    remote "mkdir -p $REMOTE_ROOT/debug/wizard && echo '{\"cancel\":true}' > $REMOTE_ROOT/debug/wizard/request.json"
    ;;
  captures)
    dest="${CAPTURES_OUT:-${XDG_STATE_HOME:-$HOME/.local/state}/lumenos/captures}"   # outside the repo: these are camera frames
    mkdir -p -m 700 "$dest"
    # A capture is complete once its .json exists (written after the .bin).
    mapfile -t want < <(remote "ls $CAPTURES 2>/dev/null" | grep -E '^[0-9A-Za-z-]+\.json$' | sed 's/\.json$//' \
                        | while read -r id; do [ -f "$dest/$id.json" ] || echo "$id"; done)
    if [ "${#want[@]}" -gt 0 ]; then
      files=(); for id in "${want[@]}"; do files+=("$id.bin" "$id.json"); done
      remote "cd $CAPTURES && tar cf - ${files[*]}" | tar xf - -C "$dest" --no-same-owner
    fi
    echo "fetched ${#want[@]} new capture(s); $(find "$dest" -maxdepth 1 -name '*.bin' | wc -l) in $dest"
    ;;
  captures-clear)
    remote "rm -rf $CAPTURES && echo cleared \$HOME/$CAPTURES"
    ;;
  label)
    "$0" captures
    exec python3 -I "$REPO/scripts/debug/label-captures.py" serve
    ;;
  *)
    sed -n '2,24p' "$0"; exit 2 ;;
esac
