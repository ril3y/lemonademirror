"""Data sources for mirror cards.

A *source* fetches something (a schedule, headlines, quotes) and turns it into a
Section: a block of Markdown the mirror can show. A *card* is one page on the
glass, made of one or more sections. lumenos-sources.py runs the sources on their
timers and publishes each card through the push API (lumenos-push.py).

Writing a source is one small class:

    from . import Source, Section, register

    @register
    class Tides(Source):
        kind = "tides"                 # the name used in sources.json
        every = 900                    # default seconds between fetches
        def configure(self, options):  # validate options once; raise ValueError on bad config
            self.station = self.option(options, "station", str)
        def fetch(self, ctx):          # return a Section, or raise to keep the last good one
            data = ctx.get_json("https://example.invalid/tides?station=" + self.station)
            return Section("| High | Low |\\n|---|---|\\n| %s | %s |" % (data["high"], data["low"]))

Then import the module in the list at the bottom of this file. Rules of the interface:

  * A source reaches the network only through ctx (get / get_json), which sets the
    User-Agent, a timeout and a size cap, and is what tests replace.
  * fetch() returns Markdown, never HTML. Text that came from outside goes through
    cell() / inline() so it cannot break a table or start formatting.
  * A source keeps no state between fetches and knows nothing about cards or the push API.
  * Pictures: a source may return small raster images in Section.thumbs, as (extension,
    bytes) pairs fetched through ctx and checked with image_kind(); its Markdown places
    picture N with the marker ![](thumb:N), counted from 0 within that section. The page
    never loads a URL; the push API saves the bytes beside the page and the UI shows only those.
"""
import json
import re
import time
import urllib.parse
import urllib.request
from dataclasses import dataclass

USER_AGENT = "LumenOS-mirror/1.0 (appliance data client)"
MIN_EVERY = 60


THUMB_MARK = re.compile(r"!\[\]\(thumb:(\d{1,2})\)")
MAX_THUMB = 96 * 1024          # one picture, bytes
MAX_THUMBS = 16                # pictures on one card
THUMB_BUDGET = 320 * 1024      # all pictures of one card, bytes (keeps the push body under 512 KB)
IMAGE_MAGIC = (("png", (b"\x89PNG\r\n\x1a\n",)), ("jpg", (b"\xff\xd8\xff",)), ("gif", (b"GIF87a", b"GIF89a")))


@dataclass(frozen=True)
class Section:
    markdown: str
    heading: str = ""          # shown above the section when a card has more than one
    thumbs: tuple = ()         # (extension, bytes) pictures; Markdown places picture N with ![](thumb:N)


def image_kind(data):
    """The file extension for PNG, JPEG, GIF or WebP bytes, by signature; None for anything else."""
    if data[:4] == b"RIFF" and data[8:12] == b"WEBP":
        return "webp"
    return next((ext for ext, magics in IMAGE_MAGIC if data.startswith(magics)), None)


class Context:
    """What a source may use: the clock and bounded HTTPS reads."""
    def __init__(self, timeout=12, max_bytes=2 * 1024 * 1024, user_agent=USER_AGENT):
        self.timeout, self.max_bytes, self.user_agent = timeout, max_bytes, user_agent

    def now(self):
        return time.time()

    def get(self, url, max_bytes=None):
        if urllib.parse.urlsplit(url).scheme != "https":
            raise ValueError("sources fetch https URLs only")
        limit = max_bytes or self.max_bytes
        request = urllib.request.Request(url, headers={"User-Agent": self.user_agent, "Accept": "*/*"})
        with urllib.request.urlopen(request, timeout=self.timeout) as reply:
            body = reply.read(limit + 1)
        if len(body) > limit:
            raise ValueError("reply is larger than %d bytes" % limit)
        return body

    def get_text(self, url, max_bytes=None):
        return self.get(url, max_bytes).decode("utf-8", "replace")

    def get_json(self, url, max_bytes=None):
        return json.loads(self.get(url, max_bytes))


class Source:
    """Base class. Subclasses set `kind`, may set `every`, and implement configure() and fetch()."""
    kind = ""
    every = 900

    def __init__(self, options):
        options = dict(options)
        options.pop("kind", None)
        every = options.pop("every", self.every)
        if type(every) not in (int, float) or not MIN_EVERY <= every <= 86400:
            raise ValueError("every must be %d..86400 seconds" % MIN_EVERY)
        self.every = every
        self.heading = self.option(options, "heading", str, "")
        self.configure(options)
        if options:
            raise ValueError("%s: unknown option %s" % (self.kind, sorted(options)[0]))

    @staticmethod
    def option(options, name, kind, default=None):
        """Take one option out of the dict, checking its type. No default = required."""
        if name not in options:
            if default is None:
                raise ValueError("missing option: " + name)
            return default
        value = options.pop(name)
        if type(value) is not kind and not (kind is float and type(value) is int):
            raise ValueError("option %s must be %s" % (name, kind.__name__))
        return value

    def configure(self, options):
        pass

    def fetch(self, ctx):
        raise NotImplementedError


REGISTRY = {}


def register(cls):
    if not re.fullmatch(r"[a-z][a-z0-9-]{1,31}", cls.kind) or cls.kind in REGISTRY:
        raise ValueError("bad or duplicate source kind: %r" % cls.kind)
    REGISTRY[cls.kind] = cls
    return cls


def create(spec):
    """One entry of a card's `sources` list -> a configured Source."""
    if not isinstance(spec, dict) or spec.get("kind") not in REGISTRY:
        raise ValueError("unknown source kind: %r (have: %s)" % (
            spec.get("kind") if isinstance(spec, dict) else spec, ", ".join(sorted(REGISTRY))))
    return REGISTRY[spec["kind"]](spec)


def inline(text, limit=200):
    """Outside text as plain Markdown text: one line, nothing in it formats."""
    text = re.sub(r"\s+", " ", str(text)).strip()[:limit]
    return re.sub(r"([\\`*_{}\[\]#|~])", r"\\\1", text)


def cell(text, limit=80):
    """Outside text for a table cell."""
    return inline(text, limit)


def compose(sections):
    """Sections of one card -> the card's Markdown. Headings appear only when there are several."""
    return compose_card(sections)[0]


def compose_card(sections, budget=THUMB_BUDGET):
    """Sections -> (Markdown, pictures). Each section's thumb:N markers are renumbered into one
    list for the card; a marker whose picture is missing or over the size budget is removed."""
    parts, thumbs, used = [], [], 0
    for section in sections:
        if section.heading and len(sections) > 1:
            parts.append("## " + inline(section.heading, 80))

        def place(match, own=section.thumbs):
            nonlocal used
            index = int(match[1])
            if index >= len(own) or len(thumbs) >= MAX_THUMBS:
                return ""
            ext, data = own[index]
            if image_kind(data) != ext or len(data) > MAX_THUMB or used + len(data) > budget:
                return ""
            used += len(data)
            thumbs.append((ext, data))
            return "![](thumb:%d)" % (len(thumbs) - 1)
        parts.append(THUMB_MARK.sub(place, section.markdown.strip()))
    return "\n\n".join(parts), thumbs


from . import maxpreps, rss, stocks, text  # noqa: E402,F401  (each module registers its source)
