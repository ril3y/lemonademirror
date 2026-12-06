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
| Camera gesture | MediaPipe hand swipe (design-kit demo) | next / previous scene *(port pending — see Status)* |

## Pieces

| File | Role |
|---|---|
| `index.html`, `theme.css`, `app.js` | the display (static web UI, no build step) |
| `lumenos-ui-state.py` | sensor bridge: light+motion → `state.json` `{scene,awake,auto,light}` |
| `lumenos-conditions.py` | **real** weather (Open-Meteo) + tides (NOAA), no API key → `conditions.json` |
| `serve-preview.sh` | desk preview: serves the UI + runs the bridge in `--sim` + fetches conditions |
| `lumenos-ui-state.service`, `lumenos-conditions.service` | systemd units (image integration, gated) |

The UI polls two JSON files relative to where it's served — `state.json`
(every 2 s) and `conditions.json` (every 60 s) — and degrades gracefully: no
state → time-of-day scene; no conditions → sample values; no presence → stays
awake. It never hard-fails if a sensor or the network is down.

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
ever transmitted, and the mirror works offline (sample values).

## Status (overnight build)

- ✅ Scenes, clock, weather, tides, wake/sleep, manual override, graceful fallback.
- ✅ Sensor bridge + real conditions fetcher wired to the existing sensor contracts.
- ⏳ **On-glass**: not validated on the physical panel (needs a user-watched,
  tone-first session). The image stays on safe defaults until then.
- ⏳ **Gesture**: the design-kit MediaPipe swipe is to be ported into `app.js`
  (needs the hand model; keyboard/drag works now).
- ⏳ **Compositor/kiosk integration**: codex-mirror-2 is wiring the Weston mirror
  shell + kiosk web runtime + HW-accel path (see `docs/lumenos-compositor-design.md`).
- ⏳ **HW video/overlay accel**: codex's GC520 2D-core lane (`docs/lumenos-gc520-enablement.md`).
