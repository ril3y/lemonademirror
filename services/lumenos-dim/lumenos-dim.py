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
import datetime
import json
import stat

FB_BLANK_UNBLANK = "0"
FB_BLANK_POWERDOWN = "4"
POLICY_API = 1

DEFAULTS = {
    "BACKLIGHT_PATH": "auto",                 # "auto" = first /sys/class/backlight/*
    "PRESENCE_FILE": "/run/lumenos/presence",
    "FULL_PCT": "100",
    "PREDIM_PCT": "12",                       # brightness during the pre-off dim cue
    "QUIET_PCT": "5",                         # the one quiet level: night clock, dark room, short idle
    "QUIET_IDLE": "0",                        # seconds of no motion -> quiet level (0 = no idle quiet step)
    "AMBIENT_FILE": "/run/lumenos/ambient-dark",  # 1 = room dark, 0 = lit; written by the presence feeder
    "IDLE_TIMEOUT": "60",                     # seconds of no motion -> backlight OFF
    "PREDIM_LEAD": "10",                      # dim cue starts this many s BEFORE off (0 = no cue)
    "RAMP_MS": "600",
    "POLL_MS": "500",
    "SOURCE_HEARTBEAT_FILE": "/run/lumenos/presence-health",
    "SOURCE_MAX_AGE": "5",
    "SETTINGS_FILE": "/etc/lumenos/settings.json",
    "MANUAL_WAKE_FILE": "/run/lumenos/manual-wake.json",
    "MANUAL_WAKE_HOLD_SEC": "30",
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
    for key in ('FULL_PCT','PREDIM_PCT','QUIET_PCT','QUIET_IDLE','IDLE_TIMEOUT','PREDIM_LEAD','RAMP_MS','POLL_MS','SOURCE_MAX_AGE','MANUAL_WAKE_HOLD_SEC'):
        value=float(cfg[key])
        if not math.isfinite(value) or value<0:
            raise ValueError('invalid dim configuration: '+key)
    if not 0<float(cfg['FULL_PCT'])<=100 or max(float(cfg['PREDIM_PCT']),float(cfg['QUIET_PCT']))>float(cfg['FULL_PCT']) or float(cfg['QUIET_PCT'])<=0:
        raise ValueError('invalid dim brightness bounds')
    if min(float(cfg[k])for k in ('IDLE_TIMEOUT','POLL_MS','SOURCE_MAX_AGE'))<=0:
        raise ValueError('dim timeout/poll bounds must be positive')
    return cfg


def read_json_file(path, limit=16384, root_only=False):
    """Bounded regular-file read; a bad/stale settings source never hangs polling."""
    fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK | os.O_NOFOLLOW | os.O_CLOEXEC)
    try:
        info = os.fstat(fd)
        if not stat.S_ISREG(info.st_mode) or info.st_size > limit:
            raise ValueError('not a bounded regular JSON file')
        if root_only and (info.st_uid != 0 or info.st_mode & 0o022):
            raise ValueError('manual wake must be root-owned and not writable by others')
        data = os.read(fd, limit + 1)
        if len(data) > limit:
            raise ValueError('JSON file too large')
        value = json.loads(data)
        if not isinstance(value, dict):
            raise ValueError('JSON object required')
        return value
    finally:
        os.close(fd)


def load_settings(path):
    """Settings are re-read each poll, so changes take effect without a restart."""
    try:
        return read_json_file(path)
    except (OSError, ValueError, UnicodeError):
        return {}


def quiet_window(settings, local_now):
    """Return this active local-time window's start, else None. [start,end).

    Equal endpoints disable the window. Missing/malformed configuration keeps the
    normal presence fail-safe. Local civil time intentionally follows system TZ/DST.
    """
    quiet = settings.get('quietHours')
    if not isinstance(quiet, dict) or quiet.get('enabled') is not True:
        return None
    def minute(value):
        if not isinstance(value, str) or len(value) != 5 or value[2] != ':':
            raise ValueError('invalid quiet-hours time')
        h, m = value[:2], value[3:]
        if not h.isascii() or not m.isascii() or not h.isdecimal() or not m.isdecimal():
            raise ValueError('invalid quiet-hours time')
        h, m = int(h), int(m)
        if h > 23 or m > 59:
            raise ValueError('invalid quiet-hours time')
        return h * 60 + m
    try:
        start, end = minute(quiet.get('start')), minute(quiet.get('end'))
    except ValueError:
        return None
    current = local_now.hour * 60 + local_now.minute
    if start == end:
        return None
    if start < end:
        if not start <= current < end:
            return None
        day = local_now.date()
    else:
        if end <= current < start:
            return None
        day = local_now.date() - datetime.timedelta(days=current < end)
    return datetime.datetime.combine(day, datetime.time(start // 60, start % 60))


def manual_wake_active(cfg, window_start, now, monotonic):
    """Reserved trusted touch/tap bridge input; presence/gesture never creates it.

    There is no producer shipped/enabled yet. An eventual privileged local input
    bridge must bind events to this boot; arbitrary browser prefs cannot wake it.
    """
    try:
        event = read_json_file(cfg['MANUAL_WAKE_FILE'], root_only=True)
        with open('/proc/sys/kernel/random/boot_id') as f:
            boot_id = f.read().strip()
        if event.get('boot_id') != boot_id or event.get('type') not in ('tap', 'touch'):
            return False
        wall, mono = event['ts'], event['ts_mono']
        if any(type(v) not in (int, float) or not math.isfinite(v) for v in (wall, mono)):
            return False
        age = monotonic - mono
        return (window_start.timestamp() <= wall <= now and
                0 <= now - wall <= float(cfg['MANUAL_WAKE_HOLD_SEC']) and
                0 <= age < float(cfg['MANUAL_WAKE_HOLD_SEC']))
    except (OSError, ValueError, UnicodeError, KeyError, TypeError, OverflowError):
        return False


def quiet_reason(cfg, settings, state, window):
    """Why the display is quiet now, else None. Every dimming cause goes through here.

    'hours' = inside the quietHours clock window; 'dark' = the feeder reports a dark room;
    'idle' = no motion for quietIdleSec. All three give the same QUIET_PCT level. Dark and
    idle need a live feeder, so a dead one still fails to full outside quiet hours.
    """
    if window is not None:
        return 'hours'
    if state['status'] != 'fresh':
        return None
    if settings.get('quietWhenDark') is not False:
        try:
            if read_scalar(cfg['AMBIENT_FILE']) == 1:
                return 'dark'
        except (OSError, ValueError):
            pass
    idle = settings.get('quietIdleSec')
    if not (type(idle) in (int, float) and math.isfinite(idle) and 0 <= idle <= 86400):
        idle = float(cfg['QUIET_IDLE'])
    return 'idle' if idle > 0 and state['presenceAge'] >= idle else None


def display_state(cfg, now=None, monotonic=None, local_now=None):
    """Read-only policy snapshot shared by the daemon and UI state bridge.

    This is intended brightness/awake policy, not a receipt of a sysfs write.
    Importing/calling this function never opens a camera or a backlight device.
    """
    now = time.time() if now is None else now
    monotonic = time.monotonic() if monotonic is None else monotonic
    local_now = datetime.datetime.fromtimestamp(now) if local_now is None else local_now
    settings = load_settings(cfg['SETTINGS_FILE'])
    window = quiet_window(settings, local_now)
    idle = settings.get('idleSleepSec')
    if type(idle) in (int, float) and math.isfinite(idle) and 1 <= idle <= 86400:
        cfg = dict(cfg, IDLE_TIMEOUT=str(idle))
    state = presence_state(cfg, now, monotonic)
    reason = quiet_reason(cfg, settings, state, window)
    state.update(quiet=reason is not None, quietReason=reason, policy_api=POLICY_API)
    if reason is not None:
        hours = settings['quietHours'] if reason == 'hours' else {}
        wake = hours.get('allowManualWake') is True and manual_wake_active(cfg, window, now, monotonic)
        # Quiet never brightens. Stillness past the idle timeout still powers off. Quiet
        # hours without nightClock are fully dark, whatever moves and even with a dead feeder.
        lit = reason != 'hours' or hours.get('nightClock') is True
        state['mode'] = 'full' if wake else ('quiet' if lit and state['mode'] != 'off' else 'off')
    state['awake'] = state['mode'] != 'off'
    return state


def display_mode(cfg, now=None, monotonic=None, local_now=None):
    return display_state(cfg, now, monotonic, local_now)['mode']


def find_backlight(path):
    if path != "auto":
        return path
    base = "/sys/class/backlight"
    try:
        entries = sorted(os.listdir(base))
    except FileNotFoundError:
        return None
    return os.path.join(base, entries[0]) if len(entries)==1 else None


def read_scalar(path):
    """Read one bounded native scalar without following a link or blocking on FIFO."""
    fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK | os.O_NOFOLLOW | os.O_CLOEXEC)
    try:
        info = os.fstat(fd)
        if not stat.S_ISREG(info.st_mode) or not 0 < info.st_size <= 128:
            raise ValueError('presence scalar must be a bounded regular file')
        body = os.read(fd, 129)
        if not 0 < len(body) <= 128:
            raise ValueError('invalid presence scalar length')
        return float(body)
    finally:
        os.close(fd)


def presence_state(cfg, now=None, monotonic=None):
    """A live feeder heartbeat distinguishes stillness from a dead/stuck feeder."""
    now=time.time() if now is None else now
    monotonic=time.monotonic() if monotonic is None else monotonic
    unavailable = {'mode': 'full', 'status': 'unavailable', 'presenceAge': None}
    try:
        last=read_scalar(cfg['PRESENCE_FILE'])
        heartbeat=read_scalar(cfg['SOURCE_HEARTBEAT_FILE'])
        if not all(math.isfinite(v)for v in (last,heartbeat)) or last>now+1:return unavailable
        age=monotonic-heartbeat
        if age<0 or age>float(cfg['SOURCE_MAX_AGE']):return unavailable
    except (OSError,ValueError):return unavailable
    idle=now-last;timeout=float(cfg['IDLE_TIMEOUT']);lead=float(cfg['PREDIM_LEAD'])
    mode='off' if idle>=timeout else ('predim' if lead>0 and idle>=max(0,timeout-lead) else 'full')
    return {'mode': mode, 'status': 'fresh', 'presenceAge': max(0.0, idle)}


def presence_mode(cfg, now=None, monotonic=None):
    return presence_state(cfg, now, monotonic)['mode']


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
    LEVEL = {"full": FULL, "predim": PREDIM, "quiet": max(1, pct(cfg["QUIET_PCT"]))}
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

    # Apply the policy before initial illumination; no full-bright startup flash
    # inside a quiet window. Administrative stop/--restore retains fail-bright.
    initial = display_mode(cfg)
    cur = 0 if initial == 'off' else LEVEL[initial]
    if initial == 'off':
        wfile(bright_path, 0); set_power(False)
    else:
        set_power(True); wfile(bright_path, cur)
    powered = initial != 'off'
    print(f"[lumenos-dim] bl={bl} max={maxb} FULL={FULL} PREDIM={PREDIM} QUIET={LEVEL['quiet']} "
          f"off@{idle_to}s predim@{predim_at}s presence={pfile}", flush=True)

    while True:
        mode = display_mode(cfg)

        if mode == "off":
            if powered:
                ramp(cur, 0)
                set_power(False)
                cur = 0
                powered = False
        else:
            lvl = LEVEL[mode]
            if not powered:
                set_power(True)
                cur = ramp(0, lvl)
                powered = True
            elif lvl != cur:
                cur = ramp(cur, lvl)

        time.sleep(poll)


if __name__ == "__main__":
    main()
