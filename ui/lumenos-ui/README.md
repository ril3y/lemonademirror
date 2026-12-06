# LumenOS UI

The portrait mirror display, built from the `design/design-kit` concept: a 9:16
screen with three scenes — **Day** (cool sea-glass), **Sunset** (warm sand),
**Night** (black-blue + amber tide) — showing clock, **real weather**, **real
tides**, and the LumenOS wordmark over a photographic/gradient background.

The sensors drive it:

| Sensor | Contract (already on the mirror) | Effect |
|---|---|---|
| Ambient light | `/run/lumenos/light.json` → `level` 0..1 (`lumenos-lightsensor`) | picks Day / Sunset / Night |
| Motion | `/run/lumenos/presence` → epoch of last motion (`lumenos-presence-cam`) | wakes / sleeps the display |
| Camera gesture | explicit browser MediaPipe preview / future trusted shared-source bridge | next/previous scene or full app; device source still unavailable |

## Pieces

| File | Role |
|---|---|
| `index.html`, `theme.css`, `app.js` | the display (static web UI, no build step) |
| `lumenos-ui-state.py` | light + shared dim policy/heartbeat → `state.json` (scene, awake, health, intended backlight mode) |
| `lumenos-conditions.py` | **real** weather (Open-Meteo) + tides (NOAA), no API key → `conditions.json` |
| `serve-preview.sh` | desk preview: serves the UI + runs the bridge in `--sim` + fetches conditions |
| `lumenos-ui-state.service`, `lumenos-conditions.service` | systemd units (image integration, gated) |

The UI polls two JSON files relative to where it's served — `state.json`
(every 2 s) and `conditions.json` (every 60 s) — and degrades gracefully: no
fresh state → time-of-day scene; no fresh conditions → unavailable; no presence → stays
awake. It never hard-fails if a sensor or the network is down.

Weather and Tides are registry apps with glance/full views; click either widget
to open it and use Back to return. The small Settings button launches the existing
Settings app. See [`apps/README.md`](apps/README.md) for app lifecycle, subscription
hooks, gesture ingress, unavailable capabilities and offline tests. DOM views do
not qualify native Wayland PiP or hardware video, and local preferences do not
prove device settings were applied.

The native state bridge requires the matching installed
`/opt/lumenos/dim/lumenos-dim.py` policy API1 and reads the same dim config/idle/
quiet-hours settings as the root daemon. Missing/old policy or stale native
heartbeat cannot leave the pixels asleep. A browser DOM presence event is not
the native root input. The browser never gets sysfs permissions. Publish state
under `/run/lumenos/ui/state.json` and expose it at the UI's relative `state.json`
URL (for example a served read-only symlink); do not use the simulated host
preview worker on the real unit. Restart both policy consumers after updating
the two Python files. See `services/lumenos-dim/README.md` for the shared contract.
Keep `/run/lumenos` root-owned0755; only its `ui/` child is mirror-owned0755.
The tmpfiles rule creates that separation on boot. Do not recursively chown the
shared sensor/capture directory to make the UI worker writable.

## Preview (no mirror, no camera needed)

```
./serve-preview.sh          # then open http://<host>:5282/?kiosk=1
```
`--sim` cycles the three scenes every 6 s so you see the transitions. Arrow
keys / horizontal drag switch scenes manually (auto resumes after 60 s).

## Location & privacy

Weather/tide location lives in `/etc/lumenos/location.conf` (or env):
`LAT`, `LON`, `TIDE_STATION` (NOAA CO-OPS id), `LOC_NAME`. It defaults to the
Palm Island reference from the design kit — **set your real values there.**
`lumenos-conditions.py` sends *only* that lat/lon + station id to the public
APIs, with a generic User-Agent. No name, email, host, or other identity is
ever transmitted, and the mirror works offline (conditions marked unavailable).

## Status (overnight build)

- ✅ Scenes, clock, weather, tides, wake/sleep, manual override, graceful fallback.
- ✅ Sensor bridge + real conditions fetcher wired to the existing sensor contracts.
- ⏳ **On-glass**: not validated on the physical panel (needs a user-watched,
  tone-first session). The image stays on safe defaults until then.
- **Gesture preview**: `gestures.js` enables the viewing browser's camera only
  after a deliberate tap in a secure context, then fetches its MediaPipe model
  from the named public CDN. This is separate from the inert local-model/shared
  source adapter in `apps/gestures.js`; it is not the mirror's device camera path.
  Device gesture and camera-to-portrait calibration remain unqualified.
- ⏳ **Compositor/kiosk integration**: codex-mirror-2 is wiring the Weston mirror
  shell + kiosk web runtime + HW-accel path (see `docs/lumenos-compositor-design.md`).
- ⏳ **HW video/overlay accel**: codex's GC520 2D-core lane (`docs/lumenos-gc520-enablement.md`).
