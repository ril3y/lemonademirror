#!/usr/bin/env python3
"""lumenos-ui-state — bridge the sensors to the LumenOS UI.

Reads the two sensor contracts already on the mirror:
  * ambient light  -> /run/lumenos/light.json   {"ok":true,"level":0..1,...}  (lumenos-lightsensor)
  * motion/presence-> /run/lumenos/presence      epoch seconds of last motion (lumenos-presence-cam)

and writes a tiny state file the UI polls:
  {"scene":"day|sunset|night","awake":true,"auto":true,"light":0.37,"ts":...}

Mapping (all tunable by env):
  light level >= DAY_AT      -> day
  SUNSET_AT <= level < DAY_AT-> sunset
  level < SUNSET_AT          -> night
Fail-safe, matching the dimmer's philosophy:
  * no/stale light.json -> fall back to the clock (time-of-day scene)
  * no/stale presence   -> awake=True (never strand the display asleep)

--sim cycles the scenes every SIM_SECS with awake=True, so a host preview shows
the transitions with no camera attached.
"""
import json
import os
import sys
import time

LIGHT = os.environ.get("LIGHT_FILE", "/run/lumenos/light.json")
PRESENCE = os.environ.get("PRESENCE_FILE", "/run/lumenos/presence")
OUT = os.environ.get("STATE_OUT", "/run/lumenos/ui-state.json")
PERIOD = float(os.environ.get("UI_STATE_PERIOD", "2.0"))
DAY_AT = float(os.environ.get("DAY_AT", "0.45"))        # level >= this => day
SUNSET_AT = float(os.environ.get("SUNSET_AT", "0.18"))  # level >= this => sunset, else night
PRESENCE_MAX_AGE = float(os.environ.get("PRESENCE_MAX_AGE", "90"))
LIGHT_MAX_AGE = float(os.environ.get("LIGHT_MAX_AGE", "30"))
SIM_SECS = float(os.environ.get("SIM_SECS", "6"))


def read_json(path):
    try:
        with open(path) as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def read_float(path):
    try:
        with open(path) as f:
            return float(f.read().strip())
    except (OSError, ValueError):
        return None


def time_of_day():
    h = time.localtime().tm_hour
    if 7 <= h < 17:
        return "day"
    if 17 <= h < 20:
        return "sunset"
    return "night"


def scene_for_level(level):
    if level >= DAY_AT:
        return "day"
    if level >= SUNSET_AT:
        return "sunset"
    return "night"


def compute():
    now = time.time()
    # --- scene from ambient light, else clock ---
    lj = read_json(LIGHT)
    level = None
    if lj and lj.get("ok") and isinstance(lj.get("level"), (int, float)):
        if now - float(lj.get("ts", 0)) <= LIGHT_MAX_AGE:
            level = float(lj["level"])
    scene = scene_for_level(level) if level is not None else time_of_day()

    # --- awake from presence (fail-safe awake) ---
    last = read_float(PRESENCE)
    awake = True if last is None else (now - last) <= PRESENCE_MAX_AGE

    return {
        "scene": scene,
        "awake": awake,
        "auto": True,
        "light": round(level, 3) if level is not None else None,
        "source": "light" if level is not None else "clock",
        "ts": round(now, 2),
    }


def write_state(rec):
    d = os.path.dirname(OUT) or "."
    os.makedirs(d, exist_ok=True)
    tmp = OUT + ".tmp"
    with open(tmp, "w") as f:
        json.dump(rec, f)
    os.replace(tmp, OUT)


def main():
    sim = "--sim" in sys.argv[1:]
    scenes = ["day", "sunset", "night"]
    i = 0
    last_flip = 0.0
    print(f"[ui-state] out={OUT} sim={sim} day>={DAY_AT} sunset>={SUNSET_AT}", flush=True)
    while True:
        if sim:
            now = time.time()
            if now - last_flip >= SIM_SECS:
                i = (i + 1) % len(scenes)
                last_flip = now
            rec = {"scene": scenes[i], "awake": True, "auto": True,
                   "light": None, "source": "sim", "ts": round(now, 2)}
        else:
            rec = compute()
        write_state(rec)
        time.sleep(PERIOD)


if __name__ == "__main__":
    main()
