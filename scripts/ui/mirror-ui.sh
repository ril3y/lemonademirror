#!/usr/bin/env bash
# mirror-ui.sh — put the repo's UI on a DEVELOPMENT mirror and run its data feeders.
# (The image build installs the same files under /usr/local/lib/lumenos-ui; this is the
# hand-deployed copy in the mirror user's home that the dev kiosk serves.)
#
#   scripts/ui/mirror-ui.sh deploy                 copy ui/lumenos-ui to the mirror, restart the
#                                                  conditions feeder and the page server, clear the
#                                                  kiosk browser's cache and reload the page
#   scripts/ui/mirror-ui.sh location ZIP [STATION] [NAME]
#                                                  write /etc/lumenos/location.conf: weather for
#                                                  that ZIP, tides for that NOAA station id, NAME as
#                                                  the tide label; then restart the feeder.
#                                                  Omitted values keep what the file already has.
#   scripts/ui/mirror-ui.sh push-on                start the push API (lumenos-push.py) on port 8788,
#                                                  creating its token on first use; prints URL + token
#   scripts/ui/mirror-ui.sh push-off               stop the push API (cards vanish from the glass)
#   scripts/ui/mirror-ui.sh push ID TITLE FILE [IMAGE]
#                                                  push a Markdown file as a card (FILE - = stdin);
#                                                  IMAGE = a PNG/JPEG/WebP/GIF shown beside the title;
#                                                  PUSH_TTL=seconds (default 3600, "null" = until deleted)
#   scripts/ui/mirror-ui.sh push-clear [ID]        remove one card, or all of them
#   scripts/ui/mirror-ui.sh sources FILE [IMAGE...]
#                                                  install FILE as /etc/lumenos/sources.json (the cards
#                                                  and their data sources), copy any IMAGEs to
#                                                  /etc/lumenos/card-images/, and (re)start the runner
#   scripts/ui/mirror-ui.sh sources-off            stop the source runner (its cards age out)
#   scripts/ui/mirror-ui.sh status                 feeder state, its log, the conditions it wrote
#
# Environment:
#   MIRROR=user@host     default mirror@192.168.1.196 (needs passwordless sudo for `location`)
#   UI_DIR=lumenos/ui/lumenos-ui   UI directory under the mirror user's home
#   MIRROR_TZ=America/New_York     timezone the feeder formats tide times in
#
# The location file stays on the mirror. Do not commit a real ZIP or coordinates to the repo.
# The feeder sends the ZIP (once per start) and the coordinates it resolves to Open-Meteo,
# and the station id to NOAA; nothing else leaves the mirror.
set -euo pipefail

MIRROR="${MIRROR:-mirror@192.168.1.196}"
UI_DIR="${UI_DIR:-lumenos/ui/lumenos-ui}"
MIRROR_TZ="${MIRROR_TZ:-America/New_York}"
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=6 "$MIRROR")
UNIT=lumenos-conditions-dev
PUSH_UNIT=lumenos-push-dev
SOURCES_UNIT=lumenos-sources-dev
HTTP_UNIT=lumenos-http-dev
HTTP_PORT=8080
KIOSK_UNIT=lumenos-cog-dev          # a transient unit: once stopped it is gone, so deploy starts it afresh
KIOSK_DISPLAY=wayland-lumenos
KIOSK_URL="http://127.0.0.1:$HTTP_PORT/ui/lumenos-ui/?kiosk=1"
PUSH_PORT="${PUSH_PORT:-8788}"
PUSH_TOKEN_FILE=/etc/lumenos/push-token

push_start() {   # only when a token exists: the service has no unauthenticated mode
  "${SSH[@]}" "export XDG_RUNTIME_DIR=/run/user/\$(id -u)
    test -s $PUSH_TOKEN_FILE || exit 0
    systemctl --user stop $PUSH_UNIT 2>/dev/null; systemctl --user reset-failed $PUSH_UNIT 2>/dev/null
    systemd-run --user --quiet --unit=$PUSH_UNIT -p WorkingDirectory=\$HOME/$UI_DIR \
      -E CARDS_OUT=\$HOME/$UI_DIR/cards.json -E PUSH_PORT=$PUSH_PORT -E PUSH_TOKEN_FILE=$PUSH_TOKEN_FILE \
      /usr/bin/python3 -I lumenos-push.py"
}
sources_start() {   # only with a config and a push token; the runner publishes through the push API
  "${SSH[@]}" "export XDG_RUNTIME_DIR=/run/user/\$(id -u)
    test -s /etc/lumenos/sources.json && test -s $PUSH_TOKEN_FILE || exit 0
    systemctl --user stop $SOURCES_UNIT 2>/dev/null; systemctl --user reset-failed $SOURCES_UNIT 2>/dev/null
    systemd-run --user --quiet --unit=$SOURCES_UNIT -p WorkingDirectory=\$HOME/$UI_DIR -E TZ=$MIRROR_TZ \
      -p StandardOutput=append:\$HOME/lumenos/sources.log -p StandardError=append:\$HOME/lumenos/sources.log \
      -E PUSH_URL=http://127.0.0.1:$PUSH_PORT/v1/cards -E PUSH_TOKEN_FILE=$PUSH_TOKEN_FILE \
      /usr/bin/python3 -I lumenos-sources.py"
}
push_token() { "${SSH[@]}" "cat $PUSH_TOKEN_FILE" </dev/null; }   # must not swallow a card on stdin
push_url() { echo "http://${MIRROR#*@}:$PUSH_PORT/v1/cards"; }

restart_feeder() {
  "${SSH[@]}" "export XDG_RUNTIME_DIR=/run/user/\$(id -u)
    systemctl --user stop $UNIT 2>/dev/null; systemctl --user reset-failed $UNIT 2>/dev/null
    systemd-run --user --quiet --unit=$UNIT -p WorkingDirectory=\$HOME/$UI_DIR \
      -E CONDITIONS_OUT=\$HOME/$UI_DIR/conditions.json -E TZ=$MIRROR_TZ \
      /usr/bin/python3 -I lumenos-conditions.py"
}

status() {
  "${SSH[@]}" "export XDG_RUNTIME_DIR=/run/user/\$(id -u)
    systemctl --user is-active $UNIT
    journalctl --user -u $UNIT -n 6 --no-pager -o cat 2>/dev/null | sed -E 's/loc=.*/loc=<set>/'
    cat \$HOME/$UI_DIR/conditions.json; echo"
}

case "${1:-}" in
  deploy)
    tar -C "$REPO/ui/lumenos-ui" --exclude=node_modules --exclude=__pycache__ \
        --exclude=state.json --exclude=conditions.json --exclude=brief.json --exclude='*.tmp' -cf - . |
      "${SSH[@]}" "mkdir -p \$HOME/$UI_DIR && tar -C \$HOME/$UI_DIR -xf -"
    restart_feeder; push_start; sleep 1; sources_start
    # Page server with Cache-Control: no-cache (see dev-server.py), in place of whatever holds the port.
    scp -q -O "$REPO/scripts/ui/dev-server.py" "${MIRROR}:lumenos/dev-server.py"
    "${SSH[@]}" "export XDG_RUNTIME_DIR=/run/user/\$(id -u)
      systemctl --user stop $HTTP_UNIT 2>/dev/null; systemctl --user reset-failed $HTTP_UNIT 2>/dev/null
      old=\$(ss -ltnpH \"sport = :$HTTP_PORT\" | sed -n 's/.*pid=\([0-9]*\).*/\1/p' | head -1)
      [ -z \"\$old\" ] || kill \$old; sleep 1
      systemd-run --user --quiet --unit=$HTTP_UNIT -p StandardOutput=append:\$HOME/lumenos/httpd.log \
        -p StandardError=append:\$HOME/lumenos/httpd.log /usr/bin/python3 -I \$HOME/lumenos/dev-server.py $HTTP_PORT \$HOME/lumenos
      systemctl --user stop $KIOSK_UNIT 2>/dev/null; systemctl --user reset-failed $KIOSK_UNIT 2>/dev/null
      rm -rf \$HOME/.cache/wpe
      test -S \$XDG_RUNTIME_DIR/$KIOSK_DISPLAY || { echo 'no compositor socket $KIOSK_DISPLAY: start the kiosk session first'; exit 1; }
      systemd-run --user --quiet --unit=$KIOSK_UNIT -E WAYLAND_DISPLAY=$KIOSK_DISPLAY -E TZ=$MIRROR_TZ \
        /usr/bin/setpriv --inh-caps=-all --ambient-caps=-all /usr/bin/cog -P wl --set-permissions=all '$KIOSK_URL'"
    sleep 6; status
    ;;
  location)
    zip="${2:?usage: location ZIP [STATION] [NAME]}"; station="${3:-}"; name="${4:-}"
    [[ "$zip" =~ ^[A-Za-z0-9][A-Za-z0-9\ -]{1,10}$ ]] || { echo "ZIP is a postal code"; exit 2; }
    [[ -z "$station" || "$station" =~ ^[0-9]{5,9}$ ]] || { echo "STATION is a NOAA CO-OPS station id (digits)"; exit 2; }
    [[ "$name" != *$'\n'* && "$name" != *"'"* && "$name" != *'#'* ]] || { echo "NAME cannot hold a quote, # or newline"; exit 2; }
    "${SSH[@]}" "sudo -n python3 -I - '$zip' '$station' '$name'" <<'PY'
import os, sys
path = "/etc/lumenos/location.conf"
values = {}
try:
    for line in open(path):
        line = line.strip()
        if line and not line.startswith("#") and "=" in line:
            key, value = line.split("=", 1)
            values[key.strip()] = value.split("#", 1)[0].strip()
except FileNotFoundError:
    pass
values["ZIP"] = sys.argv[1]
values.pop("LAT", None); values.pop("LON", None)      # the ZIP is the location now
if sys.argv[2]: values["TIDE_STATION"] = sys.argv[2]
if sys.argv[3]: values["LOC_NAME"] = sys.argv[3]
os.makedirs("/etc/lumenos", exist_ok=True)
with open(path + ".new", "w") as f:
    f.write("# LumenOS location for weather and tides (written by scripts/ui/mirror-ui.sh)\n")
    for key in sorted(values):
        f.write(f"{key}={values[key]}\n")
os.chmod(path + ".new", 0o644); os.replace(path + ".new", path)
print("wrote", path, "keys:", " ".join(sorted(values)))
PY
    restart_feeder; sleep 6; status
    ;;
  push-on)
    "${SSH[@]}" "test -s $PUSH_TOKEN_FILE || { sudo -n install -d -m0755 /etc/lumenos && umask 077 &&
      python3 -I -c 'import secrets; print(secrets.token_urlsafe(24))' > /tmp/push-token.new &&
      sudo -n install -o \$(id -un) -g \$(id -gn) -m0600 /tmp/push-token.new $PUSH_TOKEN_FILE; rm -f /tmp/push-token.new; }"
    push_start; sleep 2
    "${SSH[@]}" "export XDG_RUNTIME_DIR=/run/user/\$(id -u); systemctl --user is-active $PUSH_UNIT"
    echo "url:   $(push_url)"; echo "token: $(push_token)"
    ;;
  push-off)
    "${SSH[@]}" "export XDG_RUNTIME_DIR=/run/user/\$(id -u); systemctl --user stop $PUSH_UNIT; rm -f \$HOME/$UI_DIR/cards.json; systemctl --user is-active $PUSH_UNIT || true"
    ;;
  push)
    id="${2:?usage: push ID TITLE FILE [IMAGE]}"; title="${3:?usage: push ID TITLE FILE [IMAGE]}"; file="${4:?usage: push ID TITLE FILE [IMAGE]}"
    [ "$file" = - ] && file=/dev/stdin
    token="$(push_token)"
    python3 -I -c '
import base64, json, sys
title, ttl, path, image = sys.argv[1:5]
card = {"title": title, "markdown": open(path).read(), "ttlSec": None if ttl == "null" else float(ttl)}
if image:
    kind = {"png": "png", "jpg": "jpeg", "jpeg": "jpeg", "webp": "webp", "gif": "gif"}[image.rsplit(".", 1)[-1].lower()]
    card["image"] = "data:image/%s;base64,%s" % (kind, base64.b64encode(open(image, "rb").read()).decode())
json.dump(card, sys.stdout)' "$title" "${PUSH_TTL:-3600}" "$file" "${5:-}" |
      curl -sS --max-time 10 -X PUT -H "Authorization: Bearer $token" -H 'Content-Type: application/json' \
        --data-binary @- "$(push_url)/$id"; echo
    ;;
  push-clear)
    curl -sS --max-time 10 -X DELETE -H "Authorization: Bearer $(push_token)" "$(push_url)${2:+/$2}"; echo
    ;;
  sources)
    file="${2:?usage: sources FILE [IMAGE...]}"; shift 2
    TZ="$MIRROR_TZ" SOURCES_CONF="$file" python3 -I "$REPO/ui/lumenos-ui/lumenos-sources.py" --check   # refuse a bad config here
    scp -q -O "$file" "$@" "${MIRROR}:/tmp/"
    names="$(for f in "$@"; do basename "$f"; done)"
    "${SSH[@]}" "sudo -n install -d -m0755 /etc/lumenos/card-images
      sudo -n install -m0644 /tmp/$(basename "$file") /etc/lumenos/sources.json; rm -f /tmp/$(basename "$file")
      for n in $names; do sudo -n install -m0644 /tmp/\$n /etc/lumenos/card-images/\$n; rm -f /tmp/\$n; done"
    sources_start; sleep 12
    "${SSH[@]}" "export XDG_RUNTIME_DIR=/run/user/\$(id -u); systemctl --user is-active $SOURCES_UNIT; tail -6 \$HOME/lumenos/sources.log"
    ;;
  sources-off)
    "${SSH[@]}" "export XDG_RUNTIME_DIR=/run/user/\$(id -u); systemctl --user stop $SOURCES_UNIT; systemctl --user is-active $SOURCES_UNIT || true"
    ;;
  status) status ;;
  *) sed -n '2,37p' "$0"; exit 2 ;;
esac
