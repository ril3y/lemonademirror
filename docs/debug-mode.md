# On-glass debug mode (development mirrors)

Feedback on the mirror itself while testing dimming, presence and gestures: what
the camera sees, what the motion scores are, what the dimmer intends, and what the
backlight actually did.

It is a development-deploy tool. It is not in the packaged image: the image web
server redirects every query except `kiosk=1&input=native`, and the overlay only
loads on `?debug=1`.

## Pieces

| File | Role |
|---|---|
| `services/lumenos-debug/lumenos-debug-probe.py` | Read-only observer. Publishes `/run/lumenos/ui/debug.json` about 5 times a second. |
| `ui/lumenos-ui/debug.js` | The overlay. Loaded by `app.js` only on `?debug=1`; hidden unless a fresh snapshot exists. |
| `ui/lumenos-ui/gestures.js` | Publishes `window.lumenosGestureDebug` and `lumenos:gesture-debug` events (advisory only). |
| `scripts/debug/mirror-debug.sh` | Deploy / on / off / status / watch / frame, over SSH. |
| `scripts/dim/on-glass-test.sh` | Bounded, self-restoring live dim test with the real camera feeder. |

## Use

```sh
scripts/debug/mirror-debug.sh deploy     # copy probe + UI files (backs up what it replaces)
scripts/debug/mirror-debug.sh on         # start probe, put the kiosk on the debug URL
scripts/debug/mirror-debug.sh watch 30   # the same numbers in the terminal
scripts/debug/mirror-debug.sh off        # stop the probe; the overlay disappears
scripts/debug/mirror-debug.sh ui-normal  # kiosk back on the plain URL
```

`MIRROR=user@host` selects the unit (default `mirror@192.168.1.196`).
`PROBE_ARGS="--rotate 90 --no-mirror"` passes options to the probe.

## Reading the overlay

- **Camera preview**: upright after `--rotate` (default 270) and flipped left/right
  so it behaves like a mirror. Red cells are the grid cells that changed this frame.
  If the picture is sideways or upside down, the rotation is wrong for that unit.
- **Dimmer (large text)**: `DIM IN n s`, `OFF IN n s`, `OFF`, `NO SOURCE → FULL`
  or `QUIET HOURS`. This is the shared policy decision, the one the dimmer acts on.
- **Camera fps / screen fps** (two rows): `camera` is the rate frames really arrive from the shared loopback
  (expect 30); `analysed` is how many the probe scores and draws per second (`--fps`,
  default 10); `screen` is the browser's paint rate with the worst frame gap in the
  last second. The preview updating slowly is the analysis rate, not the camera.
- **Backlight (measured)**: the sysfs `brightness` and `bl_power` values, i.e. what
  really happened, as opposed to the policy's intent.
- **Motion bars**: the probe's own two comparators with their threshold marks:
  changed-cell percent (median-subtracted) and whole-frame mean absolute change.
- **Feeder score**: what the live presence feeder itself scored, and its threshold.
  This is the number that wakes the mirror.
- **Presence feeder**: age of the last motion the feeder published and of its heartbeat.
- **Hand signals (native, experimental)**: LEFT / RIGHT / UP / DOWN read from the
  path of the tip (top five grid rows) of the changed-cell region (`SwipeTracker` in the probe; the "Tier 0" idea
  in `lumenos-gesture-cv.md`). The yellow dot and line on the preview are the centroid
  and its last 650 ms; the dot turns red while locked (one signal per movement, released
  after 0.35 s of stillness). In debug mode only, LEFT/RIGHT also change the scene. It has
  no hand model: anything that moves that way counts, and frames where more than 25 % of
  cells change are ignored as a body. **Arming gate:** movement alone never fires. Raise a
  hand and hold it still for 0.3 s; the overlay flashes `✋ READY`, draws a green ring where
  it armed and counts down 2.5 s, and only a swipe started in that window counts. Raising,
  lowering or walking past does not fire. `PROBE_ARGS=--no-arm` removes the gate. The
  movement before the hold must be an upward raise (tip rises 6 % of frame height), and
  arming is blocked for 2 s after a signal; both rules came from the first
  `swipe-basics` wizard run, where a pause after lowering or at the end of a swipe armed
  it and the next movement fired a wrong signal. Tune with `PROBE_ARGS="--swipe-travel 0.3"`.
- **Hand shape (under the camera preview)**: when a raised hand is held, the probe takes a
  sharper patch (from a 360x640 stream, 5 fps) around it, subtracts the same patch from
  1.3 s earlier to get the hand's silhouette, and counts separate finger-width runs across
  the top of it. Three or more = `OPEN PALM`; a fist, a sleeve or one finger is "not a
  palm". Fingers must be spread: pressed together they read as one. The silhouette and
  the band where fingers were counted are drawn so a wrong verdict can be seen. By default
  the verdict is shown but does not gate; `PROBE_ARGS=--palm-gate` makes an open palm
  required to arm. No model, CPU only. **Not yet validated on a real hand** — run the
  `palm-check` wizard; it saves the patches for offline tuning.
- **Rest after a detection**: 2 s after a signal fires, 1 s after an arming window that
  went unused or was rejected. The hand-signals row shows `resting n s`.
- **Sounds**: a short blip when a raised hand arms it ("tracking you, go"), a rising
  two-note chirp when a swipe is read, a low tone when `--palm-gate` rejects a held shape.
  Played with `aplay` on the mirror's speakers; a cue is skipped rather than queued if
  one is still playing. `PROBE_ARGS="--volume 0.6"` or `--no-sound`.
- **Gestures (browser)**: state of the in-browser gesture path, including the error
  when the browser has no camera.
- **Event log**: timestamped transitions. It survives the dark period, so after a
  wake you can read when the panel went off and what woke it.
- **Banners**: `MOTION`, `PREDIM`, `OFF`, `WAKE`, `SWIPE` flash large in the centre.

## Wizards

Scripted, hands-free test runs: the glass tells the person what to do, the probe
records every frame, and the command at the desk prints the verdicts when it is done.

```sh
scripts/debug/mirror-debug.sh wizard services/lumenos-debug/wizards/swipe-basics.json
```

A wizard sits on the glass showing "WAITING FOR YOU" until a hand is raised and held
still, then runs its steps (instruction, GET READY countdown, GO countdown, ✓/✗).
Wizards are JSON files; the format is in `services/lumenos-debug/wizards/README.md`.
Results, including a full per-frame trace for offline replay, are fetched to
`~/.local/state/lumenos/wizard-results/` on the desk machine.

## Labelling detections

The hold / palm / swipe rules are hand-written, not a trained model, and they misfire
(walking past the mirror reads as palms and swipes). To tune them against truth, the probe
saves the frames behind **every** detection: the sharp frame at that moment, the reference
frame it was compared with, the judged patch, and the 1.6 s of preview before it. They go to
`~/.local/state/lumenos/captures` on the mirror (not under the served UI root; newest 300
kept; `--no-capture` turns it off). Each probe log line ends with the capture id.

    scripts/debug/mirror-debug.sh label           # fetch new captures, serve the labelling page
    scripts/debug/label-captures.py report        # detector vs labels so far
    scripts/debug/mirror-debug.sh captures-clear  # delete them from the mirror

The page shows one detection at a time with what the mirror decided and asks what was really
there (keys 1/2/3, 0 = can't tell, arrows to move; "Fetch new from mirror" pulls more).
Labels are stored next to the fetched captures in `labels.json`. The page is reachable only
with the random token in its URL; the frames are pictures of whoever stood at the mirror.

## Live dim test

```sh
scripts/debug/mirror-debug.sh on
scripts/dim/on-glass-test.sh install     # once, after changing the dimmer or feeder
IDLE=20 DURATION=75 scripts/dim/on-glass-test.sh run
```

Stand still or out of view until the panel goes dark (pre-dim at `IDLE-10` s, off at
`IDLE` s), then move in front of the camera. The script prints one line per second and
a verdict, then stops the transient units and restores full brightness. It never
creates the boot-time `enable-*` markers. `scripts/dim/on-glass-test.sh abort`
restores immediately; both units also stop themselves after `DURATION+45` s.

## Findings recorded with this mode (unit at 192.168.1.196, 2026-12-07)

- The sensor image arrives rotated: scene "up" is the right edge of the raw
  1920x1080 frame. `--rotate 270` makes it upright. Any gesture consumer must apply
  the same rotation, or a left/right swipe reads as up/down.
- Still scene, probe geometry (90x160, 5 px cells, per-cell 10): changed cells
  0.0–0.3 %, whole-frame mean-abs about 0.3.
- Still scene, feeder geometry (48x36, 3 px cells, per-cell 10): 0.0–0.5 %
  (one cell is 0.5 %). The provisional feeder threshold is 3 %.
- Live run, real feeder, `IDLE=20`: FULL → pre-dim (12) at 10 s idle → backlight
  powered off (brightness 0, `bl_power` 4) at 20 s → restored to 100 on stop. The UI
  state followed (`predim`, then `off/asleep`).
- **Not yet measured:** a person's score and wake-on-motion. Nobody moved in view
  during that run.
- The kiosk browser (cog/WPE) reports "no device found amongst 0 devices" for
  camera capture, so the in-browser gesture path cannot run on the mirror as launched.

## Privacy

Debug mode publishes a 90x160 grayscale frame to tmpfs so mounting can be checked;
the scalar-only sensors never do. It is replaced several times a second and removed
when the probe stops. Use `PROBE_ARGS=--no-preview` for scalars only, and do not
leave the probe running unattended.
