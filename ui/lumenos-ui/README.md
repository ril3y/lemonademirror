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
`ZIP` (with `COUNTRY`, default `US`) or `LAT` + `LON`, plus `TIDE_STATION` (NOAA CO-OPS
id) and `LOC_NAME`. Nothing is built in: with no location the weather and tide read
"unavailable". A ZIP is looked up once per start with Open-Meteo's geocoder; explicit
`LAT`/`LON` win over it. On a development mirror, set it with
`scripts/ui/mirror-ui.sh location ZIP [STATION] [NAME]`. Keep real values out of the repo.
`lumenos-conditions.py` sends *only* the ZIP and country (to the geocoder), the lat/lon
and the station id to the public APIs, with a generic User-Agent. No name, email, host, or other identity is
ever transmitted, and the mirror works offline (conditions marked unavailable).

## Five-day forecast

`lumenos-conditions.py` asks Open-Meteo for five days of highs, lows, conditions and rain
chance and writes them as `weather.forecast` in `conditions.json`. The home screen lists
day / high / low under the current temperature; the full Weather app adds the conditions
and rain chance. Units follow the Settings F/C choice.

## Push API: other services put text on the mirror

`lumenos-push.py` is a small HTTP service. A service pushes a **card**: a title and a
Markdown body. Cards show in the middle of the home screen as pages, one at a time, followed by a
built-in Weather page (the five-day forecast). Pages turn every 20 seconds; a swipe,
arrow key or drag turns the page at once and holds it for a minute. Supported Markdown: headings, paragraphs, bulleted / numbered /
task lists, pipe tables with alignment, fenced code, quotes, rules, and bold, italic,
strikethrough and inline code. Links show as their text. A styled span,
`[text]{pulse #f47b20 #2ec4b6}`, fades the text between two colours (`glow` gives a
steady halo; one or two `#rgb`/`#rrggbb` colours); nothing else in the braces is honoured. HTML in a card is shown as
literal characters, never run.

On a development mirror:

```sh
scripts/ui/mirror-ui.sh push-on                      # start it; prints the URL and token
scripts/ui/mirror-ui.sh push ci "CI status" report.md
scripts/ui/mirror-ui.sh push team "Home games" games.md logo.png   # with a logo beside the title
scripts/ui/mirror-ui.sh push-clear ci
```

From any service on the LAN (`$TOKEN` is the first line of `/etc/lumenos/push-token`):

```sh
# JSON
curl -X POST http://MIRROR:8788/v1/cards -H "Authorization: Bearer $TOKEN" \
  -H 'Content-Type: application/json' \
  -d '{"id":"ci","title":"CI status","markdown":"| job | state |\n|---|---|\n| api | ok |","ttlSec":900}'
# or a raw Markdown file
curl -X PUT "http://MIRROR:8788/v1/cards/ci?title=CI%20status&ttlSec=900" \
  -H "Authorization: Bearer $TOKEN" -H 'Content-Type: text/markdown' --data-binary @report.md
curl -X DELETE http://MIRROR:8788/v1/cards/ci -H "Authorization: Bearer $TOKEN"
```

| Field | Meaning |
|---|---|
| `id` | 1-64 of `A-Z a-z 0-9 . _ -`. Pushing the same id replaces the card. Omitted: a random id is returned. |
| `title` | one line, up to 120 characters; optional |
| `markdown` | the body, up to 16 KB |
| `ttlSec` | seconds until the card removes itself: default 3600, max 604800, `null` = until deleted |
| `priority` | -9..9, higher shows first; default 0 |
| `image` | optional, JSON only: a PNG, JPEG, WebP or GIF as a base64 data URL, up to 256 KB. Shown beside the title (a logo). Saved on the mirror under `card-assets/` and removed with the card; the UI never loads a remote image. |

`GET /v1/cards` lists the cards; `DELETE /v1/cards` removes all. At most 12 cards are kept;
the oldest low-priority one is dropped to make room. Every request needs the bearer token,
and there is no mode without one. Traffic is plain HTTP: trusted LAN only. If the service
stops, the UI hides the cards within two minutes. **Not yet in the image build**: there is
no packaged unit, and the image's page server does not serve `cards.json`.

## Data sources: cards that fill themselves

A **source** fetches something and turns it into a block of Markdown. A **card** is one
page on the glass, built from one or more sources stacked in order. `lumenos-sources.py`
runs each source on its own timer and publishes the cards through the push API, so a card
from a source and a card pushed by another service are the same thing to the UI.

`/etc/lumenos/sources.json`:

```json
{"cards": [
  {"id": "school", "title": "Home games", "image": "/etc/lumenos/card-images/school.png", "priority": 1,
   "sources": [{"kind": "maxpreps-schedule", "days": 10, "home_style": "pulse #f47b20 #2ec4b6",
                "teams": [{"label": "Boys Basketball", "path": "fl/town/school-mascot/basketball"}]}]},
  {"id": "brief", "title": "Markets and news",
   "sources": [{"kind": "stocks", "heading": "Markets", "symbols": ["^GSPC", "^DJI"]},
               {"kind": "rss", "heading": "Headlines", "url": "https://feeds.npr.org/1001/rss.xml", "count": 6}]}
]}
```

| Kind | Shows | Options |
|---|---|---|
| `maxpreps-schedule` | a school's upcoming games as a table | `teams` (label + MaxPreps path), `days`, `limit`, `home_style` |
| `rss` | headlines from an RSS or Atom feed | `url` (https), `count` |
| `stocks` | price and day change per symbol | `symbols` (Yahoo Finance symbols; unofficial endpoint, may break) |
| `text` | fixed Markdown from the config | `markdown` |

Every source also takes `heading` (shown when a card has several sources) and `every`
(seconds between fetches, minimum 60; each kind has a default).

```sh
scripts/ui/mirror-ui.sh sources my-sources.json logo.png   # install config + images, start the runner
python3 ui/lumenos-ui/lumenos-sources.py --dry-run         # (SOURCES_CONF=file) print each card, push nothing
python3 ui/lumenos-ui/lumenos-sources.py --check           # validate the config, no network
```

Behaviour worth knowing: a failing source keeps its last good section for three refresh
periods, then drops out; one failing source never blanks the rest of its card; a card's
lifetime is three periods, so if the runner stops the card ages out instead of going stale.

**Adding a source** is one class in `sources/`: set `kind`, validate options in
`configure()`, return a `Section` from `fetch(ctx)`, and add the module to the import
list in `sources/__init__.py` (which documents the interface in full). A source reaches
the network only through `ctx`, which is what the tests replace; see `tests/test_sources.py`.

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
