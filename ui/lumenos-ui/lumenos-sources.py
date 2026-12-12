#!/usr/bin/env python3
"""lumenos-sources — run data sources and publish their cards to the mirror.

Reads SOURCES_CONF (default /etc/lumenos/sources.json):

  {"cards": [
     {"id": "school", "title": "Home games", "image": "/etc/lumenos/card-images/school.png",
      "priority": 1,
      "sources": [{"kind": "maxpreps-schedule", "teams": [...], "days": 10}]},
     {"id": "brief", "title": "Markets and news",
      "sources": [{"kind": "stocks", "heading": "Markets", "symbols": ["^GSPC"]},
                  {"kind": "rss", "heading": "Headlines", "url": "https://...", "every": 600}]}
  ]}

Each card is one page on the glass; its sources' sections are stacked in order.
Every source runs on its own `every` timer (seconds; each kind has a default).
When any source of a card has fresh data the card is pushed through the push API
(lumenos-push.py) like any other client would, with a lifetime of three refresh
periods: if this service or a source dies, the card ages out instead of going stale.
A failing source keeps its last good section until that section is three periods old.

See sources/__init__.py for the interface and how to add a source.

  lumenos-sources.py              run forever
  lumenos-sources.py --once       fetch everything once, push, exit
  lumenos-sources.py --dry-run    fetch once and print each card's Markdown; pushes nothing
  lumenos-sources.py --check      validate the config and list the source kinds; no network

Env: SOURCES_CONF, PUSH_URL (http://127.0.0.1:8788/v1/cards), PUSH_TOKEN_FILE (/etc/lumenos/push-token)
"""
import base64
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sources  # noqa: E402

IMAGE_KINDS = {"png": "png", "jpg": "jpeg", "jpeg": "jpeg", "webp": "webp", "gif": "gif"}


class Card:
    def __init__(self, spec):
        if not isinstance(spec, dict):
            raise ValueError("a card is an object")
        unknown = set(spec) - {"id", "title", "image", "priority", "sources"}
        if unknown:
            raise ValueError("unknown card field: " + sorted(unknown)[0])
        self.id = spec.get("id")
        if not isinstance(self.id, str) or not re.fullmatch(r"[A-Za-z0-9._-]{1,64}", self.id):
            raise ValueError("card id must be 1-64 of A-Z a-z 0-9 . _ -")
        self.title = spec.get("title", "")
        self.image = spec.get("image")
        self.priority = spec.get("priority", 0)
        if not isinstance(self.title, str) or (self.image is not None and (
                not isinstance(self.image, str) or self.image.rsplit(".", 1)[-1].lower() not in IMAGE_KINDS)):
            raise ValueError("card %s: title is text and image is a .png/.jpg/.webp/.gif path" % self.id)
        if not isinstance(spec.get("sources"), list) or not spec["sources"]:
            raise ValueError("card %s: sources is a non-empty list" % self.id)
        self.sources = [sources.create(s) for s in spec["sources"]]
        self.sections = [None] * len(self.sources)      # (Section, fetched at) per source
        self.due = [0.0] * len(self.sources)
        self.period = max(s.every for s in self.sources)

    def refresh(self, ctx, now, log):
        """Fetch every source that is due. Returns True when the card's content changed."""
        changed = False
        for i, source in enumerate(self.sources):
            if now >= self.due[i]:
                self.due[i] = now + source.every
                try:
                    section = source.fetch(ctx)
                    if not isinstance(section, sources.Section) or not section.markdown.strip():
                        raise ValueError("source returned no section")
                    self.sections[i] = (section, now)
                    changed = True
                except Exception as error:               # one bad source never stops the others
                    log("card %s: %s failed: %s: %s" % (self.id, source.kind, type(error).__name__, str(error)[:200]))
            if self.sections[i] and now - self.sections[i][1] > 3 * source.every:
                self.sections[i] = None                  # too old to keep showing
                changed = True
        return changed

    def payload(self):
        """The push API body for this card, or None when no source has data."""
        live = [entry[0] for entry in self.sections if entry]
        if not live:
            return None
        markdown, thumbs = sources.compose_card(live)
        body = {"title": self.title, "markdown": markdown[:16000], "priority": self.priority,
                "ttlSec": max(600, 3 * self.period)}
        if thumbs:
            body["thumbs"] = ["data:image/%s;base64,%s" % (IMAGE_KINDS[ext], base64.b64encode(data).decode())
                              for ext, data in thumbs]
        if self.image:
            try:
                with open(self.image, "rb") as f:
                    body["image"] = "data:image/%s;base64,%s" % (
                        IMAGE_KINDS[self.image.rsplit(".", 1)[-1].lower()], base64.b64encode(f.read()).decode())
            except OSError:
                pass                                     # a missing logo must not hide the card
        return body


def load_cards(path):
    with open(path) as f:
        config = json.load(f)
    if not isinstance(config, dict) or not isinstance(config.get("cards"), list):
        raise ValueError('config must be {"cards": [...]}')
    cards = [Card(spec) for spec in config["cards"]]
    if len({card.id for card in cards}) != len(cards):
        raise ValueError("card ids must be unique")
    return cards


def push(url, token, card_id, body):
    request = urllib.request.Request(
        "%s/%s" % (url.rstrip("/"), card_id), method="PUT" if body is not None else "DELETE",
        data=None if body is None else json.dumps(body).encode(),
        headers={"Authorization": "Bearer " + token, "Content-Type": "application/json"})
    with urllib.request.urlopen(request, timeout=10) as reply:
        reply.read()


def main(argv=None):
    args = set(argv if argv is not None else sys.argv[1:])
    if args - {"--once", "--dry-run", "--check"}:
        print(__doc__)
        return 2
    log = lambda message: print("[sources] " + message, flush=True)
    cards = load_cards(os.environ.get("SOURCES_CONF", "/etc/lumenos/sources.json"))
    if "--check" in args:
        for card in cards:
            print("%s: %s" % (card.id, ", ".join("%s every %ds" % (s.kind, s.every) for s in card.sources)))
        print("source kinds: " + ", ".join(sorted(sources.REGISTRY)))
        return 0
    ctx = sources.Context()
    if "--dry-run" in args:
        for card in cards:
            card.refresh(ctx, time.time(), log)
            body = card.payload()
            print("=== %s: %s ===\n%s\n" % (card.id, card.title, body["markdown"] if body else "(no data)"))
        return 0
    url = os.environ.get("PUSH_URL", "http://127.0.0.1:8788/v1/cards")
    with open(os.environ.get("PUSH_TOKEN_FILE", "/etc/lumenos/push-token")) as f:
        token = f.readline().strip()
    log("%d cards: %s" % (len(cards), ", ".join(card.id for card in cards)))
    pushed = {}                                          # card id -> last push time
    while True:
        now = time.time()
        for card in cards:
            changed = card.refresh(ctx, now, log)
            body = card.payload()
            # Push on new content, and re-push well inside the lifetime so an unchanged card stays up.
            if body is not None and (changed or now - pushed.get(card.id, 0) > body["ttlSec"] / 3):
                try:
                    push(url, token, card.id, body)
                    pushed[card.id] = now
                    log("card %s pushed (%d bytes of Markdown)" % (card.id, len(body["markdown"])))
                except (OSError, urllib.error.URLError) as error:
                    log("card %s: push failed: %s" % (card.id, str(error)[:200]))
        if "--once" in args:
            return 0
        time.sleep(15)


if __name__ == "__main__":
    sys.exit(main())
