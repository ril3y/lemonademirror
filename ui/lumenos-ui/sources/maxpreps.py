"""maxpreps-schedule — a school's upcoming games, from MaxPreps schedule pages.

Options:
  teams       [{"label": "Boys Basketball", "path": "fl/town/school-mascot/basketball"}, ...]
              path is the team's MaxPreps URL path, without the trailing /schedule/
  days        how far ahead to list (1-30, default 10)
  limit       most rows to show (1-30, default 14)
  home_style  styled-span words for home games, e.g. "pulse #f47b20 #2ec4b6" (default: none)

Reads the schedule table's row labels ("12/19 3:30pm vs IMG Academy"), which list
every game, in the school's local time. If a page has none, it falls back to the
schema.org SportsEvent list the page embeds as JSON-LD; that list leaves out
tournament games, and its times are converted to the mirror's timezone.
"""
import datetime
import html
import json
import re

from . import Section, Source, cell, register

LD_JSON = re.compile(r'<script[^>]*type="application/ld\+json"[^>]*>(.*?)</script>', re.S)


ROW_LABEL = re.compile(r'aria-label="(\d{1,2})/(\d{1,2}) (TBA|\d{1,2}:\d{2}[ap]m) (vs|at) ([^"]{1,120})"')


def table_games(page, now):
    """[(start epoch, time known, at home, opponent)] from the schedule table's row labels."""
    today = datetime.datetime.fromtimestamp(now)
    games = set()
    for month, day, clock, side, opponent in ROW_LABEL.findall(page):
        hour = minute = 0
        if clock != "TBA":
            hour, minute = int(clock[:-2].split(":")[0]) % 12 + (12 if clock.endswith("pm") else 0), int(clock[:-2].split(":")[1])
        candidates = []
        for year in (today.year - 1, today.year, today.year + 1):      # labels carry no year: take the nearest
            try:
                candidates.append(datetime.datetime(year, int(month), int(day), hour, minute))
            except ValueError:
                pass
        if candidates:
            when = min(candidates, key=lambda d: abs((d - today).total_seconds()))
            games.add((when.timestamp(), clock != "TBA", side == "vs", html.unescape(opponent)))
    return sorted(games)


def linked_games(page):
    """The same tuples from the embedded JSON-LD event list (incomplete: no tournament games)."""
    url, events = team_events(page)
    games = []
    for event in events:
        try:
            when = datetime.datetime.fromisoformat(event["startDate"]).astimezone()
            home, away = event["homeTeam"], event["awayTeam"]
            at_home = home.get("url", "").rstrip("/") == url.rstrip("/")
            games.append((when.timestamp(), (when.hour, when.minute) != (0, 0), at_home,
                          re.sub(r"\s+High School$", "", str((away if at_home else home)["name"]))))
        except (KeyError, TypeError, ValueError, AttributeError):
            continue
    return games


def team_events(page):
    """(team url, [SportsEvent, ...]) from one schedule page."""
    for block in LD_JSON.findall(page):
        try:
            entity = json.loads(block).get("mainEntity")
        except (ValueError, AttributeError):
            continue
        if isinstance(entity, dict) and isinstance(entity.get("event"), list):
            return entity.get("url", ""), [e for e in entity["event"] if isinstance(e, dict)]
    raise ValueError("maxpreps: no schedule data on the page")


@register
class MaxPrepsSchedule(Source):
    kind = "maxpreps-schedule"
    every = 3600

    def configure(self, options):
        self.teams = self.option(options, "teams", list)
        self.days = self.option(options, "days", int, 10)
        self.limit = self.option(options, "limit", int, 14)
        self.home_style = self.option(options, "home_style", str, "")
        ok = lambda t: (isinstance(t, dict) and set(t) == {"label", "path"} and isinstance(t["label"], str)
                        and isinstance(t["path"], str) and re.fullmatch(r"[a-z0-9]+(?:[/-][a-z0-9]+)*", t["path"]))
        if not 1 <= len(self.teams) <= 12 or not all(ok(t) for t in self.teams):
            raise ValueError("maxpreps-schedule: teams is 1-12 of {label, path}")
        if not 1 <= self.days <= 30 or not 1 <= self.limit <= 30 or not re.fullmatch(r"[a-z0-9# ]{0,40}", self.home_style):
            raise ValueError("maxpreps-schedule: days/limit are 1..30; home_style is effect and colour words")

    def fetch(self, ctx):
        now = ctx.now()
        games, failures = [], 0
        for team in self.teams:
            try:
                page = ctx.get_text("https://www.maxpreps.com/%s/schedule/" % team["path"])
                found = table_games(page, now) or linked_games(page)
            except Exception:
                failures += 1                      # one team's page failing must not blank the card
                continue
            # a game with no time yet (TBA) is stamped at midnight, so keep the whole of today
            games += [(start, known, team["label"], at_home, opponent) for start, known, at_home, opponent in found
                      if now - (3 * 3600 if known else 86400) <= start <= now + self.days * 86400]
        if failures == len(self.teams):
            raise ValueError("maxpreps: every team page failed")
        rows = []
        for start, known, label, at_home, opponent in sorted(games, key=lambda g: (datetime.date.fromtimestamp(g[0]), not g[1], g[0], g[2]))[:self.limit]:
            when = datetime.datetime.fromtimestamp(start)
            clock = "TBA" if not known else "%d:%02d%s" % (when.hour % 12 or 12, when.minute, "" if when.hour >= 12 else "a")
            name = ("vs " if at_home else "@ ") + cell(opponent, 40)
            rows.append("| %s %d | %s | %s | %s |" % (when.strftime("%a"), when.day, clock, cell(label, 24),
                                                     "[%s]{%s}" % (name, self.home_style) if at_home and self.home_style else name))
        if not rows:
            return Section("No games in the next %d days." % self.days, self.heading)
        return Section("| Day | Time | Sport | Opponent |\n|:--|--:|:--|:--|\n" + "\n".join(rows), self.heading)
