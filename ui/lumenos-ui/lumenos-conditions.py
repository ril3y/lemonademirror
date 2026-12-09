#!/usr/bin/env python3
"""lumenos-conditions — real weather + tide for the LumenOS UI.

Writes conditions.json that the UI merges over its sample values:
  {"ok":true, "weather":{"temp":"76°","tempF":76.2,"desc":"Mostly sunny",
     "forecast":[{"date":"2026-12-08","hiF":78.1,"loF":61.0,"desc":"Clear","rainPct":5}, ...5 days]},
   "tide":{"text":"Rising · High 11:36 AM","phase":0.31,"loc":"Palm Island"}, "ts":...}

Sources (both free, NO API KEY):
  * weather: Open-Meteo   https://api.open-meteo.com
  * tides:   NOAA CO-OPS  https://api.tidesandcurrents.noaa.gov

Location is LAT + LON, or just ZIP: a ZIP is looked up once per run with Open-Meteo's
geocoding API (https://geocoding-api.open-meteo.com) and the coordinates it returns are
used from then on. Explicit LAT/LON win over ZIP.

PRIVACY: the only data sent out is the configured latitude/longitude (or ZIP and
country code, to the geocoder) and NOAA station id, with a generic User-Agent. No name, email, host, or other identity
is ever transmitted. Location lives in LOCATION_CONF (or env) so the owner sets
it; no location or station is baked into the image. Missing configuration/network
produces unavailable data — the mirror still works offline.

Env / LOCATION_CONF keys: LAT LON ZIP COUNTRY TIDE_STATION LOC_NAME CONDITIONS_OUT COND_PERIOD
"""
import json
import math
import os
import re
import sys
import time
import urllib.request
import urllib.parse

CONF = os.environ.get("LOCATION_CONF", "/etc/lumenos/location.conf")


def load_conf():
    cfg = {"LAT": "", "LON": "", "ZIP": "", "COUNTRY": "US", "TIDE_STATION": "",
           "LOC_NAME": "",
           "CONDITIONS_OUT": os.environ.get("CONDITIONS_OUT", "/run/lumenos/conditions.json"),
           "COND_PERIOD": "600"}
    try:
        with open(CONF) as f:
            for line in f:
                line = line.strip()
                if not line or line.startswith("#") or "=" not in line:
                    continue
                k, v = line.split("=", 1)
                cfg[k.strip()] = v.split("#", 1)[0].strip()
    except FileNotFoundError:
        pass
    cfg.update({k: os.environ[k] for k in list(cfg) if k in os.environ})
    return cfg


FORECAST_DAYS = 5
UA = {"User-Agent": "LumenOS-mirror/1.0 (appliance weather/tide client)"}
WMO = {
    0: "Clear", 1: "Mostly clear", 2: "Partly cloudy", 3: "Overcast",
    45: "Fog", 48: "Rime fog", 51: "Light drizzle", 53: "Drizzle", 55: "Heavy drizzle",
    61: "Light rain", 63: "Rain", 65: "Heavy rain", 66: "Freezing rain", 67: "Freezing rain",
    71: "Light snow", 73: "Snow", 75: "Heavy snow", 77: "Snow grains",
    80: "Light showers", 81: "Showers", 82: "Heavy showers",
    95: "Thunderstorm", 96: "Thunderstorm", 99: "Severe thunderstorm",
}


def _get(url, timeout=8):
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return json.loads(r.read().decode("utf-8"))


def _number(value):
    return value if type(value) in (int, float) and math.isfinite(value) else None


def resolve_location(cfg):
    """Fill LAT/LON from ZIP when they are not set. Returns cfg (updated in place)."""
    if cfg["LAT"] and cfg["LON"]:
        return cfg
    if not cfg["ZIP"]:
        raise ValueError("weather location is not configured")
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9 -]{1,10}", cfg["ZIP"]) or not re.fullmatch(r"[A-Za-z]{2}", cfg["COUNTRY"]):
        raise ValueError("ZIP/COUNTRY are not a postal code and a two-letter country")
    q = urllib.parse.urlencode({"name": cfg["ZIP"], "countryCode": cfg["COUNTRY"].upper(),
                                "count": "10", "language": "en", "format": "json"})
    found = _get("https://geocoding-api.open-meteo.com/v1/search?" + q).get("results") or []
    # Only a place that lists this postal code: a bare number can also match a place name.
    place = next((r for r in found if cfg["ZIP"] in (r.get("postcodes") or [])
                  and _number(r.get("latitude")) is not None and _number(r.get("longitude")) is not None), None)
    if place is None:
        raise ValueError("ZIP was not found by the geocoder")
    cfg["LAT"], cfg["LON"] = str(place["latitude"]), str(place["longitude"])
    return cfg


def daily_forecast(daily, days=FORECAST_DAYS):
    """Open-Meteo `daily` arrays -> [{date, hiF, loF, desc, rainPct}], bad days dropped."""
    if not isinstance(daily, dict):
        return []
    column = lambda key: daily.get(key) if isinstance(daily.get(key), list) else []
    out = []
    for i, date in enumerate(column("time")[:days]):
        pick = lambda key: column(key)[i] if i < len(column(key)) else None
        hi, lo = _number(pick("temperature_2m_max")), _number(pick("temperature_2m_min"))
        if not isinstance(date, str) or not re.fullmatch(r"\d{4}-\d{2}-\d{2}", date) or hi is None or lo is None:
            continue
        out.append({"date": date, "hiF": hi, "loF": lo, "desc": WMO.get(pick("weather_code"), "—"),
                    "rainPct": _number(pick("precipitation_probability_max"))})
    return out


def fetch_weather(cfg):
    resolve_location(cfg)
    q = urllib.parse.urlencode({
        "latitude": cfg["LAT"], "longitude": cfg["LON"],
        "current": "temperature_2m,weather_code",
        "daily": "weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max",
        "forecast_days": str(FORECAST_DAYS),
        "temperature_unit": "fahrenheit", "timezone": "auto",
    })
    d = _get("https://api.open-meteo.com/v1/forecast?" + q)
    cur = d.get("current", {})
    temp = _number(cur.get("temperature_2m"))
    code = cur.get("weather_code")
    return {
        "temp": f"{round(temp)}°" if temp is not None else None,
        "tempF": temp,
        "desc": WMO.get(code, "—"),
        "forecast": daily_forecast(d.get("daily")),
    }


def _fmt_time(iso):
    # NOAA "2026-12-06 11:36" -> "11:36 AM"
    try:
        t = time.strptime(iso, "%Y-%m-%d %H:%M")
        return time.strftime("%-I:%M %p", t)
    except (ValueError, TypeError):
        return iso


def fetch_tide(cfg):
    if not cfg["TIDE_STATION"]:
        raise ValueError("tide station is not configured")
    today = time.strftime("%Y%m%d")
    q = urllib.parse.urlencode({
        "begin_date": today, "range": "48", "station": cfg["TIDE_STATION"],
        "product": "predictions", "datum": "MLLW", "interval": "hilo",
        "units": "english", "time_zone": "lst_ldt", "format": "json",
    })
    d = _get("https://api.tidesandcurrents.noaa.gov/api/prod/datagetter?" + q)
    preds = d.get("predictions", [])
    now = time.time()

    def epoch(iso):
        return time.mktime(time.strptime(iso, "%Y-%m-%d %H:%M"))

    past = [p for p in preds if epoch(p["t"]) <= now]
    future = [p for p in preds if epoch(p["t"]) > now]
    if not future:
        return None
    nxt = future[0]
    rising = nxt["type"] == "H"       # next extreme is a High => tide is rising now
    text = f"{'Rising' if rising else 'Falling'} · {'High' if rising else 'Low'} {_fmt_time(nxt['t'])}"
    # phase 0..1 across the current segment (prev extreme -> next extreme)
    phase = 0.5
    if past:
        prev = past[-1]
        span = epoch(nxt["t"]) - epoch(prev["t"])
        if span > 0:
            frac = (now - epoch(prev["t"])) / span
            # rising segment climbs the curve; falling descends — keep dot readable
            phase = (0.0 + 0.5 * frac) if rising else (0.5 + 0.5 * frac)
    return {"text": text, "phase": round(phase, 3), "loc": cfg["LOC_NAME"]}


def main():
    cfg = load_conf()
    out = cfg["CONDITIONS_OUT"]
    period = float(cfg["COND_PERIOD"])
    once = "--once" in sys.argv[1:]
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
    print(f"[conditions] out={out} loc={cfg['LOC_NAME']} station={cfg['TIDE_STATION']} period={period}s", flush=True)
    while True:
        rec = {"ok": False, "ts": round(time.time(), 2)}
        try:
            rec["weather"] = fetch_weather(cfg)
        except Exception as e:
            print(f"[conditions] weather failed: {e}", file=sys.stderr)
        try:
            tide = fetch_tide(cfg)
            if tide:
                rec["tide"] = tide
        except Exception as e:
            print(f"[conditions] tide failed: {e}", file=sys.stderr)
        rec["ok"] = ("weather" in rec) or ("tide" in rec)
        tmp = out + ".tmp"
        with open(tmp, "w") as f:
            json.dump(rec, f)
        os.replace(tmp, out)
        if once:
            break
        time.sleep(period)


if __name__ == "__main__":
    main()
