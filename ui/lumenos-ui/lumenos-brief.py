#!/usr/bin/env python3
"""LumenOS ambient briefing — a local-AI one-liner for the mirror.

Reads the real conditions (weather + tide, from conditions.json) and the time of
day, asks the HOUSE LLM on the LAN for one calm, specific sentence, and writes it
to brief.json for the UI to display.

PRIVACY: this talks ONLY to the local model endpoint on the LAN (default
127.0.0.1:18090, an OpenAI-compatible llama.cpp server). Nothing leaves the
house; no account, no internet, no personal identifiers in the prompt — only the
time, the weather, and the public tide station. If the model is unreachable the
UI falls back to a static time-of-day greeting (ok:false, never a hang).

Env overrides:
  LUMENOS_LLM        full chat-completions URL (default http://127.0.0.1:18090/v1/chat/completions)
  LUMENOS_LLM_MODEL  model id (default qwen3.8-flash)
  LUMENOS_BRIEF_REFRESH  seconds between refreshes (default 900)
"""
import json, os, re, sys, time, urllib.request, urllib.error
from datetime import datetime

HERE = os.path.dirname(os.path.abspath(__file__))
COND = os.environ.get("BRIEF_CONDITIONS", os.path.join(HERE, "conditions.json"))
OUT = os.environ.get("BRIEF_OUT", os.path.join(HERE, "brief.json"))

LLM_URL = os.environ.get("LUMENOS_LLM", "")
LLM_MODEL = os.environ.get("LUMENOS_LLM_MODEL", "qwen3.8-flash")
REFRESH = int(os.environ.get("LUMENOS_BRIEF_REFRESH", "900"))

SYSTEM = (
    "You write ONE calm, specific line for a smart mirror. Rules: at most 16 words; "
    "no emojis, no quotes, no preamble, no hashtags; do NOT open with a greeting such "
    "as 'Good morning' (the mirror shows that already); ground every detail in the data "
    "you are given and never invent facts; if a detail is missing, simply omit it."
)


def part_of_day(h):
    if 5 <= h < 12: return "morning"
    if 12 <= h < 17: return "afternoon"
    if 17 <= h < 21: return "evening"
    return "night"


def read_conditions():
    try:
        with open(COND) as f:
            return json.load(f)
    except Exception:
        return {}


def build_user_prompt(now):
    c = read_conditions()
    wx = (c or {}).get("weather") or {}
    td = (c or {}).get("tide") or {}
    bits = [f"Local time: {now.strftime('%-I:%M %p')} ({part_of_day(now.hour)})."]
    if wx.get("temp") or wx.get("desc"):
        bits.append(f"Weather: {wx.get('temp','?')} {wx.get('desc','')}.".strip())
    if td.get("text"):
        loc = td.get("loc") or "the coast"
        bits.append(f"Tide at {loc}: {td['text']}.")
    bits.append("Write the mirror's one line for right now.")
    return " ".join(bits)


def clean(text):
    if not text:
        return ""
    text = text.strip().strip('"').strip("'")
    text = re.sub(r"\s+", " ", text)           # single line
    text = text.split("\n")[0].strip()
    return text[:160]


def ask_llm(user_prompt):
    if not LLM_URL:
        raise ValueError("local model endpoint is not configured")
    body = json.dumps({
        "model": LLM_MODEL,
        "max_tokens": 80,
        "temperature": 0.7,
        "chat_template_kwargs": {"enable_thinking": False},   # Qwen3: skip reasoning, go straight to the line
        "messages": [
            {"role": "system", "content": SYSTEM},
            {"role": "user", "content": user_prompt},
        ],
    }).encode()
    req = urllib.request.Request(
        LLM_URL, data=body,
        headers={"content-type": "application/json", "user-agent": "lumenos-brief/1"},
    )
    with urllib.request.urlopen(req, timeout=40) as r:
        data = json.load(r)
    return clean(data["choices"][0]["message"].get("content", ""))


def write(obj):
    obj = {**obj, "ts": int(time.time())}
    tmp = OUT + ".tmp"
    with open(tmp, "w") as f:
        json.dump(obj, f)
    os.replace(tmp, OUT)


def once():
    now = datetime.now()
    try:
        line = ask_llm(build_user_prompt(now))
        if line:
            write({"ok": True, "text": line, "model": LLM_MODEL})
            print(f"[brief] {line}", flush=True)
        else:
            write({"ok": False, "reason": "empty"})
            print("[brief] empty response", flush=True)
    except (urllib.error.URLError, OSError, KeyError, ValueError) as e:
        write({"ok": False, "reason": str(e)[:80]})
        print(f"[brief] unavailable: {e}", flush=True)


def main():
    loop = "--once" not in sys.argv
    once()
    if not loop:
        return
    last_hour = datetime.now().hour
    while True:
        # wake early if the hour rolls over, so morning/evening lines refresh promptly
        slept = 0
        while slept < REFRESH:
            time.sleep(min(60, REFRESH - slept))
            slept += 60
            if datetime.now().hour != last_hour:
                break
        last_hour = datetime.now().hour
        once()


if __name__ == "__main__":
    main()
