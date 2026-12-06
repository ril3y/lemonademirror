#!/usr/bin/env python3
"""lumenos-dim — turn the Mirror backlight OFF when there is no motion/presence,
and back ON (full) on motion. Optionally dims briefly as an "about to sleep" cue
in the last seconds before switching off. Reduces LCD image persistence, power
and heat.

OFF is a real power-off: brightness 0 AND bl_power = FB_BLANK_POWERDOWN (4), so
the backlight is actually cut, not just set to minimum duty.

Presence contract:
  PRESENCE_FILE holds the epoch seconds (float) of the LAST detected motion,
  written atomically by ANY source — lumenos-presence-cam (provisional), the
  future lumenos-gesture service, a PIR, or `date +%s > PRESENCE_FILE`.

Fail-safe:
  - PRESENCE_FILE missing/unreadable => no source => stay FULL (never leave the
    panel dark because a feeder died or was never started).
  - SIGTERM/SIGINT => power on + restore FULL, then exit.
"""
import os
import sys
import time
import signal
import math

FB_BLANK_UNBLANK = "0"
FB_BLANK_POWERDOWN = "4"

DEFAULTS = {
    "BACKLIGHT_PATH": "auto",                 # "auto" = first /sys/class/backlight/*
    "PRESENCE_FILE": "/run/lumenos/presence",
    "FULL_PCT": "100",
    "PREDIM_PCT": "12",                       # brightness during the pre-off dim cue
    "IDLE_TIMEOUT": "60",                     # seconds of no motion -> backlight OFF
    "PREDIM_LEAD": "10",                      # dim cue starts this many s BEFORE off (0 = no cue)
    "RAMP_MS": "600",
    "POLL_MS": "500",
    "SOURCE_HEARTBEAT_FILE": "/run/lumenos/presence-health",
    "SOURCE_MAX_AGE": "5",
}


def load_conf(path):
    cfg = dict(DEFAULTS)
    try:
        with open(path) as f:
            for line in f:
                line = line.strip()
                if not line or line.startswith("#") or "=" not in line:
                    continue
                k, v = line.split("=", 1)
                cfg[k.strip()] = v.split("#", 1)[0].strip()   # tolerate inline comments
    except FileNotFoundError:
        pass
    for k in list(cfg):                        # env overrides conf
        if k in os.environ:
            cfg[k] = os.environ[k]
    for key in ('FULL_PCT','PREDIM_PCT','IDLE_TIMEOUT','PREDIM_LEAD','RAMP_MS','POLL_MS','SOURCE_MAX_AGE'):
        value=float(cfg[key])
        if not math.isfinite(value) or value<0:
            raise ValueError('invalid dim configuration: '+key)
    if not 0<float(cfg['FULL_PCT'])<=100 or float(cfg['PREDIM_PCT'])>float(cfg['FULL_PCT']):
        raise ValueError('invalid dim brightness bounds')
    if min(float(cfg[k])for k in ('IDLE_TIMEOUT','POLL_MS','SOURCE_MAX_AGE'))<=0:
        raise ValueError('dim timeout/poll bounds must be positive')
    return cfg


def find_backlight(path):
    if path != "auto":
        return path
    base = "/sys/class/backlight"
    try:
        entries = sorted(os.listdir(base))
    except FileNotFoundError:
        return None
    return os.path.join(base, entries[0]) if len(entries)==1 else None


def presence_mode(cfg, now=None, monotonic=None):
    """A live feeder heartbeat distinguishes stillness from a dead/stuck feeder."""
    now=time.time() if now is None else now
    monotonic=time.monotonic() if monotonic is None else monotonic
    try:
        with open(cfg['PRESENCE_FILE'])as f:last=float(f.read().strip())
        with open(cfg['SOURCE_HEARTBEAT_FILE'])as f:heartbeat=float(f.read().strip())
        if not all(math.isfinite(v)for v in (last,heartbeat)) or last>now+1:return 'full'
        age=monotonic-heartbeat
        if age<0 or age>float(cfg['SOURCE_MAX_AGE']):return 'full'
    except (OSError,ValueError):return 'full'
    idle=now-last;timeout=float(cfg['IDLE_TIMEOUT']);lead=float(cfg['PREDIM_LEAD'])
    if idle>=timeout:return 'off'
    return 'predim' if lead>0 and idle>=max(0,timeout-lead) else 'full'


def read_int(p, default=None):
    try:
        with open(p) as f:
            return int(f.read().strip())
    except Exception:
        return default


def main():
    restoring=sys.argv[1:]==['--restore']
    try:
        cfg = load_conf(os.environ.get("LUMENOS_DIM_CONF", "/etc/lumenos/dim.conf"))
    except ValueError:
        if not restoring:raise
        # Restore is best-effort even after an invalid edited config; only the
        # unambiguous single-device default may be used as a fallback.
        cfg=dict(DEFAULTS)
    bl = find_backlight(cfg["BACKLIGHT_PATH"])
    if not bl:
        print("[lumenos-dim] no backlight device found", file=sys.stderr)
        sys.exit(1)

    maxb = read_int(os.path.join(bl, "max_brightness"), 100) or 100
    bright_path = os.path.join(bl, "brightness")
    power_path = os.path.join(bl, "bl_power")

    def pct(p):
        return max(0, min(maxb, round(float(p) / 100.0 * maxb)))

    FULL = pct(cfg["FULL_PCT"])
    PREDIM = pct(cfg["PREDIM_PCT"])
    idle_to = float(cfg["IDLE_TIMEOUT"])
    lead = float(cfg["PREDIM_LEAD"])
    predim_at = max(0.0, idle_to - lead)
    ramp_ms = float(cfg["RAMP_MS"])
    poll = float(cfg["POLL_MS"]) / 1000.0
    pfile = cfg["PRESENCE_FILE"]

    def wfile(path, val):
        try:
            with open(path, "w") as f:
                f.write(str(val))
            return True
        except Exception as e:
            print(f"[lumenos-dim] write {path} failed: {e}", file=sys.stderr)
            return False

    def set_power(on):
        # Best-effort: not every backlight exposes bl_power; brightness 0 still cuts pwm_bl.
        wfile(power_path, FB_BLANK_UNBLANK if on else FB_BLANK_POWERDOWN)

    def ramp(frm, to):
        if frm == to:
            return frm
        steps = min(abs(to - frm), 30) or 1
        dt = (ramp_ms / 1000.0) / steps
        for i in range(1, steps + 1):
            wfile(bright_path, round(frm + (to - frm) * i / steps))
            time.sleep(dt)
        return to

    def wake_full(*_):
        set_power(True)
        wfile(bright_path, FULL)
        sys.exit(0)

    if restoring:
        set_power(True);wfile(bright_path,FULL);return
    if sys.argv[1:]:raise ValueError('unsupported dim argument')

    signal.signal(signal.SIGTERM, wake_full)
    signal.signal(signal.SIGINT, wake_full)

    # start: powered on, full
    set_power(True)
    wfile(bright_path, FULL)
    cur = FULL
    powered = True
    print(f"[lumenos-dim] bl={bl} max={maxb} FULL={FULL} PREDIM={PREDIM} "
          f"off@{idle_to}s predim@{predim_at}s presence={pfile}", flush=True)

    while True:
        mode = presence_mode(cfg)

        if mode == "off":
            if powered:
                ramp(cur, 0)
                set_power(False)
                cur = 0
                powered = False
        else:
            lvl = FULL if mode == "full" else PREDIM
            if not powered:
                set_power(True)
                cur = ramp(0, lvl)
                powered = True
            elif lvl != cur:
                cur = ramp(cur, lvl)

        time.sleep(poll)


if __name__ == "__main__":
    main()
