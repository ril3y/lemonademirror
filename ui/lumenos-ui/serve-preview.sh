#!/usr/bin/env bash
# Host preview of the LumenOS UI — open http://<host>:${PORT:-5282}/?kiosk=1
# Runs the sensor bridge in --sim (cycles day/sunset/night so you see transitions
# with no camera) and fetches REAL weather+tide once if the host has internet.
# For the real mirror the sensors drive it live; this is just the desk preview.
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
PORT="${PORT:-5282}"
cd "$DIR"

# real conditions (best-effort; falls back to sample values offline)
CONDITIONS_OUT="$DIR/conditions.json" COND_PERIOD=900 python3 "$DIR/lumenos-conditions.py" >/tmp/lumenos-cond.log 2>&1 &
# simulated scene/awake state written into the served dir
STATE_OUT="$DIR/state.json" SIM_SECS="${SIM_SECS:-6}" python3 "$DIR/lumenos-ui-state.py" --sim >/tmp/lumenos-state.log 2>&1 &

echo "LumenOS UI preview on http://0.0.0.0:${PORT}/?kiosk=1  (Ctrl-C to stop)"
exec python3 -m http.server "$PORT" --bind 0.0.0.0
