# LumenOS manual-deploy inventory — what was hand-assembled on the live unit

**Why this file exists:** the running Mirror (`ssh mirror@192.168.1.196`, Debian 13
trixie, kernel 6.18.60) was brought up to a working LumenOS kiosk by a series of
**manual** SSH installs during the 2026-12-06 session (NOT a flash). A reflash
(the `#9` userdata / `boot_b #4` recipe) **wipes all of this**. This is the
spec for baking the hand-assembled state into the **image build** (codex) and the
flash/install flow into **lemonshatter** (codex-mirror-2) so the result is
reproducible, not manual. Captured from a live read-only snapshot on 2026-12-06.

Secrets (Wi-Fi SSID/PSK, keys, PARTUUID) are intentionally NOT recorded here.

## 1. Packages installed by hand (beyond the base image)
- `cog` 0.18.4 (WPE WebKit kiosk browser) + `libwpewebkit-2.0` 2.48.3, platform module `wl` (libcogplatform-wl.so)
- `weston` 14.0.2 (kiosk/DRM compositor)
- GStreamer **GObject-Introspection** (declared dep of the presence diagnostic, e508525):
  `python3-gi` 3.50.0, `gir1.2-gstreamer-1.0` 1.26.2, `gir1.2-gst-plugins-base-1.0` 1.26.2
  (+ pulled `libgirepository-1.0-1` 1.84.0, `gir1.2-girepository-2.0`). Install with `--no-install-recommends`.
- `gst-launch-1.0` CLI 1.26.2 present (base).

## 2. systemd units (installed, state as of snapshot)
- `/etc/systemd/system/lumenos-kiosk.service` — User=mirror, PAMName=login, TTYPath=/dev/tty1,
  Conflicts=getty@tty1, ExecStart=launch-kiosk.sh. State: **disabled/active** (NOT enabled-on-boot;
  the running instance is a detached login-session cog, see §5).
- `/etc/systemd/system/lumenos-dim.service` — gated by ConditionPathExists=/etc/lumenos/sensors/enable-dim-prototype;
  ExecStopPost `--restore`. State: **disabled/inactive**, gate marker ABSENT (watched-test only).
- `/etc/systemd/system/lumenos-presence-cam.service` — gated by enable-presence-cam-prototype.
  State: **disabled/inactive**, gate marker ABSENT.
- `camhub.service` — `/usr/local/sbin/camhub.sh`: /dev/video0 (ov5640 1080p30) → v4l2loopback **/dev/video10**
  via `ffmpeg -c:v copy` (NOT a compression path). State: **enabled/active** (sole raw-sensor owner).
  Requires the `v4l2loopback` kernel module (exclusive_caps=1, card "Mirror-Camera").

## 3. /opt + /etc payload (root-owned)
- `/opt/lumenos/dim/lumenos-dim.py` (0755), `/opt/lumenos/dim/lumenos-presence-cam.py` (0755)
  — repo `services/lumenos-dim/` (shared presence/quiet-hours policy `display_state()`, 36625bc/6e49b1c/5bc922b).
- `/etc/lumenos/dim.conf` (0644) — repo `services/lumenos-dim/dim.conf`.
- `/opt/lumenos/diagnostics/diagnose-presence.py` (0755) — repo `scripts/camera/diagnose-presence.py`
  (e508525), SHA256 `369b1f22f1c0fa6cec7e5e387166e5960b4fee7daa401c1cc090cac0dc8d36d3`; evidence dir
  `/opt/lumenos/diagnostics/evidence/` (mirror:mirror).

## 4. Served UI + feeders (`/home/mirror/lumenos/`)
- `ui/lumenos-ui/` = repo `ui/lumenos-ui/` (index.html, app.js, apps/, theme.css, gestures.js — current HEAD 5423d34).
- `design/` = repo `design/design-kit/`.
- Feeders (run as mirror): `lumenos-conditions.py` (→conditions.json), `lumenos-brief.py`
  (LUMENOS_LLM=http://192.168.1.221:18090/v1/chat/completions, →brief.json),
  `lumenos-ui-state.py` (STATE_OUT=/run/lumenos/ui/state.json, LUMENOS_DIM_CONF=/etc/lumenos/dim.conf, NO --sim).
- Static server: `python3 -m http.server 8080` bound 127.0.0.1 serving /home/mirror/lumenos.
- Served `state.json` is a read-only symlink → `/run/lumenos/ui/state.json`.

## 5. Kiosk launch (`/home/mirror/lumenos/launch-kiosk.sh`) — full, authoritative
```bash
#!/bin/bash
export TZ=America/New_York
export XDG_RUNTIME_DIR=/run/user/1000
URL="http://127.0.0.1:8080/ui/lumenos-ui/?kiosk=1"
LOG=/home/mirror/lumenos
( speaker-test -t sine -f 880 -l 1 >/dev/null 2>&1 & p=$!; sleep 1; kill $p 2>/dev/null ) 2>/dev/null || true
/usr/bin/weston --backend=drm --renderer=gl --drm-device=card1 \
  --config=/home/mirror/panel-test/weston.ini --socket=wayland-lumenos \
  --log="$LOG/weston.log" &
WPID=$!
for i in $(seq 1 40); do [ -S "$XDG_RUNTIME_DIR/wayland-lumenos" ] && break; sleep 0.25; done
export WAYLAND_DISPLAY=wayland-lumenos
# sandbox KEPT: --set-permissions grants camera; setpriv sheds the login session's
# ambient caps so bwrap works (never WEBKIT_DISABLE_SANDBOX).
setpriv --inh-caps=-all --ambient-caps=-all cog -P wl --set-permissions=all "$URL" >"$LOG/cog.log" 2>&1 &
wait $WPID
```
- Weston config: `/home/mirror/panel-test/weston.ini` (backend=drm, renderer=gl, shell=kiosk,
  output LVDS-1 **transform=rotate-90** mandatory portrait, gbm-format=xrgb8888, DRM card1=LCDIF).
- Known cog "wl not supported" race: cog must launch AFTER weston's wayland socket exists (the loop
  above waits on the socket); a full `systemctl restart` can still hit the race — the reliable path is
  cog launched detached against an already-running weston (current running instance, login session scope).

## 6. Runtime dirs (need a tmpfiles.d rule in the image)
- `/run/lumenos` = **root:root 0755** (holds root feeder outputs: presence, presence-health).
- `/run/lumenos/ui` = **mirror:mirror 0755** (the only path the unprivileged UI worker writes: ui-state.json).
  Non-recursive ownership split (6e49b1c). On tmpfs → recreate each boot via tmpfiles.d.

## 7. System config
- **Timezone = America/New_York** (`/etc/localtime` symlink; also `TZ` exported in launch-kiosk.sh).
  The base image shipped `Etc/UTC`, which made the on-glass clock read UTC ("6pm" at 1pm). Image must ship Eastern.

## 8. Known gaps / not-yet-in-image
- No `/etc/lumenos/settings.json` writer yet (UI settings live in browser localStorage; quiet-hours/idle
  for the native dim path need a trusted writer).
- Native **motion detector unqualified**: lumenos-presence-cam's luminance frame-diff did NOT detect a
  hand wave (flat ~5 noise floor, lit scene). Under joint investigation (cover/uncover diagnostic staged).
  Do NOT enable lumenos-presence-cam/-dim at boot until the detector is qualified.
- GC520 2D GPU: host-only M0 only (see `lumenos-gc520-60fps-plan.md`); nothing on the image depends on it yet.

## 9. Image-capture findings and completed source integration (2026-12-06)
- The initial audit found only the unreleased Qt scaffold. **That gap is closed in source and a full generic image build:** `d39ef73` / `eede3b7` / `e745630` package and select the web/Cog kiosk, mandatory runtime/GI dependencies, source feeders, services and receipts. See `docs/web-kiosk-image.md` and the completed-build section in `docs/lumenos-build.md`. This does not claim cold-boot/on-panel qualification of the new image or two-clean-build byte identity.
- The captured manual `launch-kiosk.sh` below is historical evidence, not the image entrypoint. Source integration replaces its fixed assumptions:
  - DRM card index is discovered by LCDIF platform identity by managed Weston on tty2. Cog is its unprivileged client and uses bounded registry/`xdg_wm_base` plus matching HTTP-component readiness; `setpriv` drops inherited/ambient capabilities and WPE bwrap remains enabled. No fixed `card1` or duplicate Weston/VT owner.
  - America/New_York is the image profile default, overridden by firstboot TIMEZONE. The launcher does not export TZ.
  - Location and the optional model endpoint are configured through `/etc/lumenos/kiosk.conf`; no owner location/model address is baked into generic feeder defaults. Missing configuration yields unavailable data.
- Exact unit/seat facts (full source saved at `agent-mail/gc520-evidence-20261206/kiosk-camhub-units.txt`):
  `lumenos-kiosk.service` uses `PAMName=login`, `TTYPath=/dev/tty1`, `Conflicts=getty@tty1`, `UnsetEnvironment=` of the GL overrides, `ExecStopPost=+systemctl start getty@tty1`. `camhub.service` runs `camhub.sh` (ov5640→csis→csi via `camset.sh`, media-ctl link check, `ffmpeg -c:v copy`). User `mirror` groups: video(44), render(990), input(994), audio, sudo.
- **Payload paths:** static web assets are root-owned under `/usr/share/lumenos/www`; `/home/mirror/lumenos` is a compatibility symlink to that served tree. Feeders execute root-owned source under `/usr/local/lib/lumenos-ui` and publish only under `/run/lumenos/ui`. `/opt/lumenos/dim` and diagnostics are installed from source; prototype markers remain absent. The image uses separate managed services instead of copying the manual monolithic launcher.
- **lemonshatter** is now its own standalone Git repository. Frozen host-file preparation was independently reviewed and committed as `b57fe9f`; user-approved registration is `39da10c`. Device writes, target claim, per-unit final-root provisioning and the actual flash/readback engine remain unavailable. All further core edits remain held.
