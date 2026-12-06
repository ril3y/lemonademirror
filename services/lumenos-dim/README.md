# lumenos-dim — motion-gated backlight power-off

Turns the Mirror's backlight **off** when no motion/presence is detected, and back
on (full) the moment motion returns. Reduces LCD image persistence, power draw and
heat during the long idle stretches a wall mirror spends unattended.

On this hardware the panel is an **LVDS LCD** (`/sys/class/backlight/backlight`,
`pwm_bl`, 0–100 scale) — so this is backlight control, not OLED burn-in protection;
the benefit is persistence + power/heat. OFF is a true power-off: `brightness 0`
**and** `bl_power = 4` (FB_BLANK_POWERDOWN).

## Components

| File | Role |
|---|---|
| `lumenos-dim.py` | The dimmer daemon. Reads presence, powers the backlight off/on. The durable piece. |
| `lumenos-presence-cam.py` | **Provisional** motion source: tiny GRAY8 camera frames via GStreamer, frame-diff → presence. |
| `dim.conf` | Config → `/etc/lumenos/dim.conf`. |
| `lumenos-dim.service` / `lumenos-presence-cam.service` | systemd units. |

## Presence contract (the clean seam)

`lumenos-dim` never touches the camera. It only reads **`/run/lumenos/presence`**,
a file whose contents are the epoch seconds of the last detected motion, written
atomically (temp + rename). Any source can feed it:

- `lumenos-presence-cam` (shipped here, provisional)
- the planned **`lumenos-gesture`** service (intended to emit this same signal and
  then **supersede** the camera feeder — disable `lumenos-presence-cam` at that point)
- a hardware PIR, or a manual test: `date +%s > /run/lumenos/presence`

Fail-safe: if the presence file is **missing/unreadable** (no source at all), the
dimmer stays at **FULL** — it will never strand the panel dark because a feeder died.

## Behaviour

```
motion now ............................. FULL
no motion for (IDLE_TIMEOUT - PREDIM_LEAD) ... dim to PREDIM_PCT  (the "about to sleep" cue)
no motion for IDLE_TIMEOUT .............. backlight OFF (power-off)
motion again ............................ power on + ramp to FULL
```

Set `PREDIM_LEAD=0` to cut straight to off with no dim cue. Defaults: off after
60 s idle, 10 s dim cue before that.

## Privacy

The provisional feeder captures **48×36 grayscale** at 5 fps, diffs consecutive
frames in RAM, and stores nothing. No images are written to disk.

## Deploy (not auto-run; on-glass test is user-watched / tone-first)

```
install -D -m0755 lumenos-dim.py            /opt/lumenos/dim/lumenos-dim.py
install -D -m0755 lumenos-presence-cam.py   /opt/lumenos/dim/lumenos-presence-cam.py
install -D -m0644 dim.conf                   /etc/lumenos/dim.conf
install -D -m0644 lumenos-dim.service        /etc/systemd/system/lumenos-dim.service
install -D -m0644 lumenos-presence-cam.service /etc/systemd/system/lumenos-presence-cam.service
systemctl daemon-reload
systemctl enable --now lumenos-presence-cam.service lumenos-dim.service
```

Quick manual test without the camera (prove the dimmer alone):
```
mkdir -p /run/lumenos
date +%s > /run/lumenos/presence   # wave = refresh this; stop and watch it go off
```
