#!/usr/bin/env python3
"""lumenos-debug-probe — on-glass debug feed for dim / presence / gesture testing.

A read-only OBSERVER. It publishes one JSON snapshot that the kiosk UI's debug
overlay (ui/lumenos-ui/debug.js) draws on the mirror, so a person standing at the
glass can see what the sensors and the dimmer think is happening:

  * a tiny upright grayscale camera preview (is the camera mounted/aimed right?)
  * which grid cells changed, and both motion scores against their thresholds
  * the presence contract files (last-motion age, feeder heartbeat age)
  * the shared dim policy decision and the seconds left before pre-dim / off
  * the MEASURED backlight sysfs values (the policy only reports intent)
  * which sensor/dim services are running, and a timestamped event log

It never writes the presence/heartbeat files, never touches the backlight, never
opens the raw sensor (/dev/video0) and never changes a camera control. It reads
camhub's shared loopback like the other consumers.

PRIVACY: unlike the scalar-only sensors, debug mode DOES publish a low-resolution
grayscale frame (default 90x160) so mounting can be checked. It lives only in
tmpfs (/run), is replaced several times a second and is removed on exit. Run with
--no-preview to publish scalars only. Do not leave the probe running unattended.

Stdlib only (the mirror has no numpy/PIL); ffmpeg does capture, scale and rotate.
"""
import argparse
import base64
import collections
import importlib.util
import json
import math
import os
import queue
import signal
import statistics
import subprocess
import sys
import tempfile
import threading
import time
import wave
import zlib

ROTATE_FILTERS = {0: [], 90: ["transpose=1"], 180: ["hflip", "vflip"], 270: ["transpose=2"]}
UNITS = ("camhub", "lumenos-dim", "lumenos-presence-cam", "lumenos-motion", "lumenos-lightsensor")


def output_size(width, height, rotate):
    """Frame size after rotation; width/height describe the UNROTATED scaled frame."""
    if rotate not in ROTATE_FILTERS:
        raise ValueError("rotate must be 0, 90, 180 or 270")
    return (height, width) if rotate in (90, 270) else (width, height)


def ffmpeg_command(device, width, height, rotate, mirror, sharp=None):
    """One camera reader, up to two outputs.

    stdout: every source frame, tiny (so the reader can count the camera's REAL
    frame rate; analysis runs at --fps on the newest one).
    sharp = (width, height, fps, fd): a second, sharper grayscale stream on an
    inherited pipe, used only to look at the hand's shape when it is held still.
    """
    turn = ROTATE_FILTERS[rotate] + (["hflip"] if mirror else [])
    small = ",".join([f"scale={width}:{height}:flags=fast_bilinear"] + turn)
    head = ["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-f", "v4l2", "-i", device]
    raw = ["-pix_fmt", "gray", "-f", "rawvideo"]
    if not sharp:
        return head + ["-vf", small] + raw + ["-"]
    sw, sh, sfps, fd = sharp
    big = ",".join([f"fps={sfps}", f"scale={sw}:{sh}:flags=fast_bilinear"] + turn)
    # Two independent per-output filter chains, NOT one split graph: with a shared
    # graph the 5 fps branch paces the small one and its frames arrive in bursts.
    return head + ["-vf", small] + raw + ["pipe:1", "-vf", big] + raw + [f"pipe:{fd}"]


def crop(frame, width, height, x0, y0, cw, ch):
    """Rows of a clamped rectangle from a gray frame; returns (rows, x0, y0, cw, ch)."""
    cw, ch = min(cw, width), min(ch, height)
    x0, y0 = max(0, min(width - cw, x0)), max(0, min(height - ch, y0))
    return [frame[(y0 + y) * width + x0:(y0 + y) * width + x0 + cw] for y in range(ch)], x0, y0, cw, ch


def silhouette(current, reference, threshold=22):
    """What is in `current` that was not in `reference`: rows of 0/1.

    The reference is the same patch about a second earlier, before the hand was
    raised, so a still person and a cluttered room cancel and only the hand (and
    forearm) remain. The median difference is removed first so an exposure step
    does not light up the whole patch.
    """
    diffs = [[c - r for c, r in zip(crow, rrow)] for crow, rrow in zip(current, reference)]
    shift = statistics.median([d for row in diffs for d in row]) if diffs else 0
    return [bytes(1 if abs(d - shift) > threshold else 0 for d in row) for row in diffs]


def row_runs(row):
    """(start, length) of each run of foreground in one mask row."""
    runs, start = [], None
    for x, bit in enumerate(row):
        if bit and start is None:
            start = x
        elif not bit and start is not None:
            runs.append((start, x - start)); start = None
    if start is not None:
        runs.append((start, len(row) - start))
    return runs


def clean_mask(mask):
    """Remove camera speckle and everything but the biggest shape.

    Real patches (first palm-check run) showed two things a raw difference mask
    gets wrong: salt-and-pepper noise that reads as extra "fingers", and a ghost
    of the hand where it was in the reference frame. A 3x3 majority vote removes
    the speckle; keeping only the largest connected shape drops the stray blobs.
    """
    height, width = len(mask), len(mask[0]) if mask else 0
    if height < 3 or width < 3:
        return mask
    across = [[a + b + c for a, b, c in zip(b"\0" + row[:-1], row, row[1:] + b"\0")] for row in mask]
    blank = [0] * width
    voted = [bytes(1 if a + b + c >= 5 else 0 for a, b, c in zip(across[y - 1] if y else blank, across[y],
                                                               across[y + 1] if y + 1 < height else blank))
             for y in range(height)]
    # connected shapes, built from row runs with a small union-find
    parent, area, runs_by_row = [], [], []
    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]; i = parent[i]
        return i
    for y, row in enumerate(voted):
        current = []
        for start, length in row_runs(row):
            index = len(parent); parent.append(index); area.append(length)
            for other, ostart, olength in (runs_by_row[y - 1] if y else []):
                if ostart < start + length and start < ostart + olength:
                    a, b = find(index), find(other)
                    if a != b:
                        parent[b] = a; area[a] += area[b]
            current.append((index, start, length))
        runs_by_row.append(current)
    if not parent:
        return voted
    best = max({find(i) for i in range(len(parent))}, key=lambda root: area[root])
    out = []
    for runs in runs_by_row:
        row = bytearray(width)
        for index, start, length in runs:
            if find(index) == best:
                row[start:start + length] = b"\x01" * length
        out.append(bytes(row))
    return out


def top_profile(mask, top, depth):
    """For each column, how far below `top` the shape starts (None if it does not
    start within `depth` rows). This is the upper outline of the hand."""
    width = len(mask[0])
    profile = [None] * width
    for y in range(top, min(len(mask), top + depth)):
        row = mask[y]
        for x in range(width):
            if profile[x] is None and row[x]:
                profile[x] = y - top
    return profile


def count_peaks(profile, prominence):
    """Fingertips = bumps on the upper outline that stand `prominence` rows above
    the dips on both sides. Columns with no shape count as a dip."""
    floor = max((v for v in profile if v is not None), default=0) + prominence + 1
    heights = [floor - (floor if v is None else v) for v in profile] + [0]   # taller = nearer the top
    peaks, best, low, rising = [], 0, 0, True
    for x, value in enumerate(heights):
        if rising:
            if value > best:
                best, best_x = value, x
            elif best - value >= prominence:            # dropped enough: that was a peak
                peaks.append(best_x); rising, low = False, value
        else:
            if value < low:
                low = value
            elif value - low >= prominence:             # climbed enough: a new bump starts
                rising, best, best_x = True, value, x
    return peaks


def palm_score(mask, min_run=3, need_fingers=3):
    """Open palm or not, from a cleaned hand silhouette. No model.

    Counts fingertips: separate bumps along the upper outline of the shape. A
    spread hand has four or five; a fist or a flat hand with the fingers together
    is one smooth dome; a sleeve or a shoulder is a slope. Only the outline is
    used, so shadows and holes inside the hand do not matter (the first real
    captures had a fist full of holes that row-by-row counting read as fingers).
    Fingers pressed together read as one: the hand must be spread.
    """
    height, width = len(mask), len(mask[0]) if mask else 0
    fill = sum(sum(row) for row in mask) / (height * width) if height and width else 0.0
    out = {"open": False, "fingers": 0, "fill": round(fill, 3), "handWidth": 0, "top": None, "band": 0, "why": ""}
    if not 0.02 <= fill <= 0.6:
        out["why"] = "nothing new in view" if fill < 0.02 else "too much changed"
        return out
    solid = [sum(row) >= min_run for row in mask]
    top = next((y for y in range(height - 2) if solid[y] and solid[y + 1] and solid[y + 2]), None)
    if top is None:
        out["why"] = "no solid shape"
        return out
    extents = []
    for row in mask[top:top + height // 2]:              # the hand, not the forearm below it
        runs = row_runs(row)
        if runs:
            extents.append(runs[-1][0] + runs[-1][1] - runs[0][0])
    hand = sorted(extents)[int(0.8 * (len(extents) - 1))]
    band = max(6, int(0.6 * hand))                       # fingers are about half a hand-width long
    prominence = max(2, round(0.07 * hand))
    peaks = count_peaks(top_profile(mask, top, band), prominence)
    fingers = len(peaks)
    out.update(fingers=fingers, handWidth=hand, top=top, band=band, peaks=peaks, open=fingers >= need_fingers,
               why="" if fingers >= need_fingers else
               ("no fingertips" if not fingers else f"only {fingers} fingertip{'s' if fingers != 1 else ''}"))
    return out


def cell_means(frame, width, height, gx, gy):
    """Mean luma of each grid cell (row-major). Block means reject pixel noise."""
    if len(frame) != width * height or not (0 < gx <= width and 0 < gy <= height):
        raise ValueError("frame/grid size mismatch")
    out = []
    for row in range(gy):
        y0, y1 = row * height // gy, (row + 1) * height // gy
        for col in range(gx):
            x0, x1 = col * width // gx, (col + 1) * width // gx
            total = 0
            for y in range(y0, y1):
                base = y * width
                total += sum(frame[base + x0:base + x1])
            out.append(total / ((y1 - y0) * (x1 - x0)))
    return out


def motion_scores(cells, previous, per_cell):
    """Two comparators, side by side.

    changed_pct  median-subtracted changed-cell fraction (the lumenos-motion idea:
                 a uniform exposure step cancels, local movement does not).
    mean_abs     whole-frame mean absolute change (what lumenos-presence-cam uses).
    """
    if previous is None or len(previous) != len(cells):
        return {"changed_pct": None, "mean_abs": None, "shift": None, "mask": ""}
    delta = [c - p for c, p in zip(cells, previous)]
    shift = statistics.median(delta)
    bits = [abs(d - shift) > per_cell for d in delta]
    mask = "".join("1" if b else "0" for b in bits)
    return {"changed_pct": round(100.0 * sum(bits) / len(bits), 1),
            "mean_abs": round(sum(abs(d) for d in delta) / len(delta), 2),
            "shift": round(shift, 2), "mask": mask}


class SwipeTracker:
    """EXPERIMENTAL hand-signal detector: direction from the changed-cell centroid.

    This is the "Tier 0" idea in docs/lumenos-gesture-cv.md. It has no shape model:
    it knows where luma changed and which way that moved, not that it was a hand.
    Coordinates are fractions of the UPRIGHT, mirrored frame, so "left" is the
    viewer's left. One signal per movement: after firing it stays locked until the
    view has been quiet for `release` seconds.

    Arming gate (`arm=True`): movement alone never fires. A hand-sized movement
    that then HOLDS STILL for `hold` seconds arms the tracker for `arm_window`
    seconds, and only a swipe that starts inside that window counts. Raise, pause,
    swipe. The movement before the hold must itself be a RAISE (the tip rose by
    `raise_min` of the frame height): pausing after lowering the hand, at the end
    of a swipe, or after walking does not arm. After a signal fires, arming is
    blocked for `cooldown` seconds so the return stroke cannot become a second,
    opposite signal. (Both rules come from the first swipe-basics wizard run.)
    Every detection is followed by a rest: `cooldown` after a signal, `refractory`
    after an arming window that went unused or was rejected. `rest_until` says when. That makes the signal deliberate without any shape model: raising or
    lowering the hand, reaching for something, or walking past does not fire.
    It still cannot tell an open palm from a fist.
    """

    def __init__(self, min_cells=4, max_pct=25.0, window=0.65, release=0.35,
                 travel_x=0.25, travel_y=0.18, drift_x=0.20, drift_y=0.15, tip_rows=5,
                 arm=True, hold=0.3, arm_window=2.5, raise_min=0.06, cooldown=2.0, refractory=1.0,
                 heat_decay=0.995, heat_limit=10.0, max_step=0.3, speck=3):
        self.speck = speck
        # heat: at 15 fps a cell that changes in more than ~5% of frames over ~13 s is flicker
        self.heat, self.heat_decay, self.heat_limit, self.hot, self.max_step = [], heat_decay, heat_limit, 0, max_step
        self.raise_min, self.cooldown, self.refractory, self.rest_until = raise_min, cooldown, refractory, 0.0
        self.tip_rows = tip_rows
        self.arm, self.hold, self.arm_window = arm, hold, arm_window
        self.armed_until, self.armed_at, self.last_hand, self.just_armed = 0.0, None, None, False
        self.just_held, self.held_at = False, None     # any hand-sized movement that then held still
        self.min_cells, self.max_pct, self.window, self.release = min_cells, max_pct, window, release
        self.travel_x, self.travel_y, self.drift_x, self.drift_y = travel_x, travel_y, drift_x, drift_y
        self.trail = collections.deque()
        self.locked, self.quiet_since, self.centroid, self.cells = False, None, None, 0

    def update(self, stamp, mask, gx, gy):
        """Feed one frame's changed-cell mask; returns a signal dict or None."""
        raw = [i for i, bit in enumerate(mask) if bit == "1"] if len(mask) == gx * gy else []
        # Flicker: a ceiling light, a monitor, a bright edge. Such cells change again and
        # again in the same place; a hand passes through a cell for a frame or two. Each
        # cell keeps a decaying count of how often it changed and is ignored while that
        # is high. (Labelled captures: three cells at the ceiling kept stealing the "tip",
        # which read as a raised hand in an empty room.)
        if len(self.heat) != gx * gy:
            self.heat = [0.0] * (gx * gy)
        self.heat = [h * self.heat_decay for h in self.heat]
        for i in raw:
            self.heat[i] += 1.0
        self.hot = sum(1 for h in self.heat if h > self.heat_limit)
        calm = [i for i in raw if self.heat[i] <= self.heat_limit]
        # A hand is a moving PATCH. Scattered single cells are noise, however many there
        # are: keep only groups of at least `speck` touching cells (a hand and the
        # forearm under it may be two groups, so not just the largest).
        left, hits = set(calm), []
        while left:
            stack, group = [left.pop()], []
            while stack:
                i = stack.pop(); group.append(i)
                x, y = i % gx, i // gx
                for nx in (x - 1, x, x + 1):
                    for ny in (y - 1, y, y + 1):
                        j = ny * gx + nx
                        if 0 <= nx < gx and 0 <= ny < gy and j in left:
                            left.remove(j); stack.append(j)
            if len(group) >= self.speck:
                hits += group
        hits.sort()
        self.cells = len(hits)
        usable = self.cells >= self.min_cells and 100.0 * len(raw) / (gx * gy) <= self.max_pct
        self.just_armed = self.just_held = False
        if not usable:
            self.centroid = None
            self.quiet_since = stamp if self.quiet_since is None else self.quiet_since
            if 100.0 * len(raw) / (gx * gy) > self.max_pct:   # a body moved: that is not a held hand
                self.last_hand, self.armed_until = None, 0.0
            elif (self.arm and self.last_hand and stamp > self.armed_until
                    and self.hold <= stamp - self.quiet_since and stamp - self.last_hand[0] <= self.hold + 1.0):
                self.just_held, self.held_at = True, self.last_hand[1:]
                raised = len(self.trail) >= 2 and self.trail[0][2] - self.trail[-1][2] >= self.raise_min
                if raised and stamp >= self.rest_until:
                    self.armed_until, self.armed_at = stamp + self.arm_window, self.last_hand[1:]
                    self.rest_until = self.armed_until + self.refractory   # a detection, used or not, is followed by a rest
                    self.just_armed, self.locked = True, False
                    self.trail.clear()
                self.last_hand = None
            if stamp - self.quiet_since >= self.release:
                self.locked = False
                self.trail.clear()
            return None
        self.quiet_since = None
        # Track the TIP of the moving region, not its whole centroid. A raised hand
        # drags a forearm into view below it; averaging the arm in pulls the point
        # down and reads as a downward jump before the sideways move. The tip is the
        # top `tip_rows` rows, starting at the first row with two changed cells (one
        # stray noisy cell must not become the tip).
        per_row = collections.Counter(i // gx for i in hits)
        top = next((row for row in sorted(per_row) if per_row[row] >= 2), min(per_row))
        tip = [i for i in hits if top <= i // gx < top + self.tip_rows]
        cx = sum(i % gx + 0.5 for i in tip) / (len(tip) * gx)
        cy = sum(i // gx + 0.5 for i in tip) / (len(tip) * gy)
        self.centroid = (round(cx, 3), round(cy, 3))
        self.last_hand = (stamp, round(cx, 3), round(cy, 3))
        if self.trail and (abs(cx - self.trail[-1][1]) > self.max_step or abs(cy - self.trail[-1][2]) > self.max_step):
            self.trail.clear()                         # a hand does not teleport: that is a different thing moving
        self.trail.append((stamp, cx, cy))
        while self.trail and stamp - self.trail[0][0] > self.window:
            self.trail.popleft()
        if self.locked or len(self.trail) < 3 or (self.arm and stamp > self.armed_until):
            return None
        for then, ox, oy in self.trail:               # oldest first: longest travel wins
            dx, dy = cx - ox, cy - oy
            direction = None
            if abs(dx) >= self.travel_x and abs(dy) <= self.drift_y:
                direction = "left" if dx < 0 else "right"
            elif abs(dy) >= self.travel_y and abs(dx) <= self.drift_x:
                direction = "up" if dy < 0 else "down"
            if direction:
                self.locked, self.armed_until, self.last_hand = True, 0.0, None
                self.rest_until = stamp + self.cooldown
                return {"dir": direction, "dx": round(dx, 2), "dy": round(dy, 2),
                        "ms": round(1000 * (stamp - then)), "cells": self.cells}
        return None

    def reject(self, stamp):
        """Undo an arming (the held thing was not an open palm) and rest briefly."""
        self.armed_until, self.just_armed = 0.0, False
        self.rest_until = stamp + self.refractory


STATS = {"min": min, "max": max, "median": statistics.median, "mean": statistics.fmean,
         "last": lambda v: v[-1], "count": len}
OPS = {">=": lambda a, b: a >= b, "<=": lambda a, b: a <= b, ">": lambda a, b: a > b,
       "<": lambda a, b: a < b, "==": lambda a, b: a == b}
DIRECTIONS = ("left", "right", "up", "down")


def load_wizard(path):
    """Read and validate a wizard script (JSON). See wizards/README.md for the format.

    Everything a wizard shows or checks comes from this file; nothing about a
    particular test is built into the probe.
    """
    with open(path) as f:
        text = f.read(65537)
    if len(text) > 65536:
        raise ValueError("wizard file too large")
    spec = json.loads(text)
    if not isinstance(spec, dict):
        raise ValueError("wizard must be a JSON object")
    if spec.get("cancel") is True:
        return {"cancel": True}
    ident, steps = spec.get("id"), spec.get("steps")
    if not isinstance(ident, str) or not ident or not all(c.isalnum() or c in "-_" for c in ident) or len(ident) > 48:
        raise ValueError("wizard id must be 1-48 letters, digits, - or _")
    if not isinstance(steps, list) or not 1 <= len(steps) <= 40:
        raise ValueError("wizard needs 1-40 steps")
    seen = set()
    for step in steps:
        if not isinstance(step, dict) or not isinstance(step.get("id"), str) or step["id"] in seen:
            raise ValueError("each step needs a unique string id")
        seen.add(step["id"])
        if not isinstance(step.get("say"), str) or not 0 < len(step["say"]) <= 160:
            raise ValueError(f"step {step['id']}: 'say' must be 1-160 characters")
        for key, low, high, default in (("ready", 0, 30, 3), ("seconds", 0.5, 120, 5)):
            value = step.setdefault(key, default)
            if type(value) not in (int, float) or not low <= value <= high:
                raise ValueError(f"step {step['id']}: '{key}' must be {low}-{high}")
        if step.get("snapshot", False) not in (False, True, "preview", "full"):
            raise ValueError(f"step {step['id']}: snapshot must be false, \"preview\" or \"full\"")
        signals = step.get("signals")
        if signals is not None and (not isinstance(signals, list) or any(d not in DIRECTIONS for d in signals)):
            raise ValueError(f"step {step['id']}: signals must list left/right/up/down")
        for check in step.setdefault("checks", []):
            if (not isinstance(check, dict) or not isinstance(check.get("metric"), str) or check.get("stat") not in STATS
                    or check.get("op") not in OPS or type(check.get("value")) not in (int, float)):
                raise ValueError(f"step {step['id']}: each check needs metric, stat, op and a numeric value")
    spec.setdefault("title", ident)
    # How the wizard begins. Default: sit and wait until the person raises a hand
    # and holds it still (the arming gate), so nothing is recorded while they are
    # still walking over. {"on": "now"} starts immediately.
    start = spec.setdefault("start", {})
    if not isinstance(start, dict) or start.setdefault("on", "raise-hand") not in ("raise-hand", "now"):
        raise ValueError("start.on must be \"raise-hand\" or \"now\"")
    start.setdefault("say", "Raise your hand and hold it still to begin")
    timeout = start.setdefault("timeout", 180)
    if not isinstance(start["say"], str) or not 0 < len(start["say"]) <= 160 or type(timeout) not in (int, float) or not 5 <= timeout <= 900:
        raise ValueError("start needs a 'say' of 1-160 characters and a timeout of 5-900 seconds")
    return spec


class Wizard:
    """Walks a person through scripted steps on the glass and records what the
    sensors saw during each one. Pure state machine: feed it samples, read view().

    Per step: a READY phase (instruction shown, countdown) then a GO phase in which
    every analysed frame's numbers are recorded. At the end of GO the step's
    `signals` and `checks` expectations are evaluated, so the verdict appears on
    the mirror immediately and lands in the result file.
    """

    def __init__(self, spec, start, can_wait=True):
        self.spec, self.steps = spec, spec["steps"]
        self.start = spec.get("start") or {"on": "now"}
        waiting = can_wait and self.start["on"] == "raise-hand"     # no arming gate -> nothing to wait for
        self.index, self.phase, self.phase_start = 0, "waiting" if waiting else "ready", start
        self.started_wall, self.step_start = time.time(), start
        self.samples, self.signals, self.armed, self.snapshot = [], [], 0, None
        self.results, self.done, self.cancelled = [], False, False
        self.attachments = []
        self.trace, self.trace_start = [], None      # every frame after the start trigger, READY phases included
        self.wants_full_snapshot = None        # set to a step id when the probe should grab one

    def _step(self):
        return self.steps[self.index]

    def update(self, stamp, sample=None, signal_dir=None, just_armed=False, frame=None, size=None):
        """Advance the clock and, during GO, record one analysed frame."""
        if self.done:
            return
        step = self._step()
        elapsed = stamp - self.phase_start
        if self.phase == "waiting":
            if just_armed:
                self.phase, self.phase_start, self.step_start = "ready", stamp, stamp
            elif elapsed >= self.start["timeout"]:
                self.cancel()
            return
        if sample is not None and len(self.trace) < 20000:
            self.trace_start = stamp if self.trace_start is None else self.trace_start
            self.trace.append(dict(sample, t=round(stamp - self.trace_start, 3), step=step["id"], phase=self.phase,
                                   signal=signal_dir, armed=bool(just_armed)))
        # People act as soon as they read the instruction, not when the countdown
        # says GO (first palm-check run: every detection fell in the lead-in and was
        # lost). So the whole step is recorded and judged; READY is only pacing.
        since = stamp - self.step_start
        if sample is not None:
            self.samples.append(dict(sample, t=round(since, 3)))
        if signal_dir:
            self.signals.append({"dir": signal_dir, "t": round(since, 3)})
        if just_armed:
            self.armed += 1
        if self.phase == "ready":
            if elapsed >= step["ready"]:
                self.phase, self.phase_start = "go", stamp
            return
        want = step.get("snapshot", False)
        if want and self.snapshot is None and elapsed >= step["seconds"] / 2:
            if want == "full":
                self.snapshot, self.wants_full_snapshot = {"kind": "full"}, step["id"]
            elif frame is not None and size:
                self.snapshot = {"kind": "preview", "w": size[0], "h": size[1],
                                 "gray": base64.b64encode(frame).decode("ascii")}
        if elapsed >= step["seconds"]:
            self.results.append(self._finish(step))
            self.index += 1
            self.phase, self.phase_start, self.step_start = "ready", stamp, stamp
            self.samples, self.signals, self.armed, self.snapshot = [], [], 0, None
            self.done = self.index >= len(self.steps)

    def _finish(self, step):
        metrics = {}
        for sample in self.samples:
            for key, value in sample.items():
                if key != "t" and type(value) in (int, float):
                    metrics.setdefault(key, []).append(value)
        summary = {key: {"min": min(v), "max": max(v), "median": round(statistics.median(v), 2), "count": len(v)}
                   for key, v in metrics.items()}
        checks = []
        if step.get("signals") is not None:
            got = [s["dir"] for s in self.signals]
            checks.append({"label": "signals " + (", ".join(step["signals"]) or "none"),
                           "got": got, "ok": got == step["signals"]})
        for check in step["checks"]:
            if check["metric"] == "armed":
                values = [self.armed]
            else:
                values = metrics.get(check["metric"], [])
            got = STATS[check["stat"]](values) if values else None
            ok = got is not None and OPS[check["op"]](got, check["value"])
            checks.append({"label": check.get("label") or f"{check['stat']} {check['metric']} {check['op']} {check['value']}",
                           "got": None if got is None else round(got, 2), "ok": ok})
        return {"id": step["id"], "say": step["say"], "seconds": step["seconds"],
                "ok": all(c["ok"] for c in checks) if checks else None,
                "checks": checks, "signals": self.signals, "armed": self.armed,
                "summary": summary, "samples": self.samples, "snapshot": self.snapshot}

    def attach(self, kind, data):
        """Keep a bulky capture (e.g. the palm patches) with the run, for offline replay."""
        if not self.done and self.phase != "waiting" and len(self.attachments) < 60:
            self.attachments.append(dict(data, kind=kind, step=self._step()["id"], phase=self.phase))

    def cancel(self):
        self.cancelled = self.done = True

    def view(self, stamp):
        """What the overlay shows right now."""
        passed = sum(1 for r in self.results if r["ok"] is True)
        failed = sum(1 for r in self.results if r["ok"] is False)
        last = self.results[-1] if self.results else None
        out = {"id": self.spec["id"], "title": self.spec["title"], "total": len(self.steps),
               "passed": passed, "failed": failed, "done": self.done, "cancelled": self.cancelled,
               "last": None if last is None else {"id": last["id"], "ok": last["ok"],
                                                  "checks": [{"label": c["label"], "ok": c["ok"], "got": c["got"]} for c in last["checks"]]}}
        if not self.done:
            step = self._step()
            length = {"waiting": self.start.get("timeout", 0), "ready": step["ready"]}.get(self.phase, step["seconds"])
            out.update(step=self.index + 1, stepId=step["id"],
                       say=self.start["say"] if self.phase == "waiting" else step["say"], phase=self.phase,
                       remaining=round(max(0.0, length - (stamp - self.phase_start)), 1), length=length)
        return out

    def result(self):
        return {"api": 1, "id": self.spec["id"], "title": self.spec["title"],
                "started": round(self.started_wall, 2), "finished": round(time.time(), 2),
                "cancelled": self.cancelled, "completed": len(self.results), "total": len(self.steps),
                "passed": sum(1 for r in self.results if r["ok"] is True),
                "failed": sum(1 for r in self.results if r["ok"] is False), "steps": self.results,
                "trace": self.trace, "attachments": self.attachments}


def read_scalar(path):
    try:
        with open(path) as f:
            return float(f.read(128).strip())
    except (OSError, ValueError):
        return None


def read_json(path):
    try:
        with open(path) as f:
            value = json.loads(f.read(65536))
        return value if isinstance(value, dict) else None
    except (OSError, ValueError):
        return None


def read_backlight(base="/sys/class/backlight"):
    try:
        names = sorted(os.listdir(base))
    except OSError:
        return None
    if len(names) != 1:
        return None
    out = {"name": names[0]}
    for key in ("brightness", "actual_brightness", "max_brightness", "bl_power"):
        value = read_scalar(os.path.join(base, names[0], key))
        out[key] = None if value is None else int(value)
    out["lit"] = bool(out["brightness"]) and out["bl_power"] == 0
    return out


def load_policy(path):
    spec = importlib.util.spec_from_file_location("lumenos_debug_dim_policy", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    if getattr(module, "POLICY_API", None) != 1:
        raise ValueError("unsupported dim policy API")
    return module


def policy_snapshot(policy, conf_path, now, monotonic):
    """The same decision the dimmer and the UI use, plus the countdown to act."""
    try:
        cfg = policy.load_conf(conf_path)
        state = policy.display_state(cfg, now, monotonic)
        settings = policy.load_settings(cfg["SETTINGS_FILE"])
        timeout = float(cfg["IDLE_TIMEOUT"])
        idle = settings.get("idleSleepSec")
        if type(idle) in (int, float) and 1 <= idle <= 86400:
            timeout = float(idle)
        lead = float(cfg["PREDIM_LEAD"])
        age = state.get("presenceAge")
        out = {"ok": True, "mode": state["mode"], "awake": state["awake"],
               "status": state["status"], "quiet": state["quiet"],
               "presenceAge": None if age is None else round(age, 1),
               "idleTimeout": timeout, "predimLead": lead,
               "presenceFile": cfg["PRESENCE_FILE"], "heartbeatFile": cfg["SOURCE_HEARTBEAT_FILE"],
               "heartbeatMaxAge": float(cfg["SOURCE_MAX_AGE"])}
        if age is not None:
            out["offIn"] = round(max(0.0, timeout - age), 1)
            out["predimIn"] = round(max(0.0, timeout - lead - age), 1) if lead > 0 else None
        return out
    except Exception as error:                      # debug must keep reporting
        return {"ok": False, "error": f"{type(error).__name__}: {error}"}


def unit_states(units=UNITS):
    try:
        result = subprocess.run(["systemctl", "is-active", *units], capture_output=True,
                                text=True, timeout=3)
        lines = result.stdout.split()
    except (OSError, subprocess.SubprocessError):
        lines = []
    return {u: (lines[i] if i < len(lines) else "unknown") for i, u in enumerate(units)}


class EventLog:
    """Short timestamped history, so what happened while the panel was dark is
    still on screen when it comes back."""

    def __init__(self, size=40):
        self.items = collections.deque(maxlen=size)
        self.last = {}

    def add(self, message, now=None):
        now = time.time() if now is None else now
        self.items.append({"ts": round(now, 2), "msg": message})
        print(f"[debug-probe] {time.strftime('%H:%M:%S', time.localtime(now))} {message}", flush=True)

    def changed(self, key, value, message, now=None):
        """Log only on a transition; the first observation sets the baseline."""
        if key in self.last and self.last[key] != value:
            self.add(message, now)
        self.last[key] = value


TONES = {"ready": ((1175, 0.07),),                       # one short blip: "I see your hand, go"
         "signal": ((1175, 0.05), (1568, 0.08)),         # rising pair: a swipe was read
         "reject": ((392, 0.12),)}                       # low: held, but not accepted


def write_tone(path, notes, volume=0.35, rate=48000):
    """A tiny stereo WAV: sine notes with a few ms of fade so they click-free."""
    frames = bytearray()
    for freq, seconds in notes:
        count, fade = int(rate * seconds), int(rate * 0.006)
        for n in range(count):
            gain = min(1.0, n / fade, (count - n) / fade)
            value = int(32767 * volume * gain * math.sin(2 * math.pi * freq * n / rate))
            frames += value.to_bytes(2, "little", signed=True) * 2
    with wave.open(path, "wb") as out:
        out.setnchannels(2); out.setsampwidth(2); out.setframerate(rate)
        out.writeframes(bytes(frames))


class Sounds:
    """Audible feedback so the person does not have to read the glass. Never
    blocks the loop and never queues: a cue is skipped if one is still playing."""

    def __init__(self, enabled, volume):
        self.files, self.playing, self.dir = {}, None, None
        if not enabled:
            return
        try:
            self.dir = tempfile.mkdtemp(prefix="lumenos-debug-tones-")
            for name, notes in TONES.items():
                self.files[name] = os.path.join(self.dir, name + ".wav")
                write_tone(self.files[name], notes, volume)
        except OSError as error:
            print(f"[debug-probe] sounds unavailable: {error}", file=sys.stderr)
            self.files = {}

    def play(self, name):
        if name not in self.files or (self.playing and self.playing.poll() is None):
            return
        try:
            self.playing = subprocess.Popen(["aplay", "-q", self.files[name]],
                                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except OSError:
            self.files = {}                               # no aplay: stay silent

    def close(self):
        for path in self.files.values():
            try:
                os.unlink(path)
            except OSError:
                pass
        if self.dir:
            try:
                os.rmdir(self.dir)
            except OSError:
                pass


class Camera(threading.Thread):
    """Keeps only the newest small frame; a stalled pipe shows up as a stale age.
    With a sharp stream it also keeps the last couple of seconds of sharp frames."""

    def __init__(self, build_command, frame_bytes, sharp_bytes=0, sharp_keep=30):
        super().__init__(daemon=True)
        self.build_command, self.frame_bytes, self.sharp_bytes = build_command, frame_bytes, sharp_bytes
        self.lock = threading.Lock()
        self.frame, self.stamp, self.count, self.error = None, 0.0, 0, None
        self.sharp = collections.deque(maxlen=sharp_keep)
        self.proc = None
        self.stopping = False

    def _read_sharp(self, stream):
        with stream:
            while not self.stopping:
                data = stream.read(self.sharp_bytes)
                if len(data) < self.sharp_bytes:
                    return
                with self.lock:
                    self.sharp.append((time.monotonic(), data))

    def run(self):
        while not self.stopping:
            try:
                read_fd = write_fd = None
                if self.sharp_bytes:
                    read_fd, write_fd = os.pipe()
                self.proc = subprocess.Popen(self.build_command(write_fd), stdout=subprocess.PIPE,
                                             stderr=subprocess.PIPE, pass_fds=(write_fd,) if write_fd else ())
                if write_fd:
                    os.close(write_fd)
                    threading.Thread(target=self._read_sharp, args=(os.fdopen(read_fd, "rb"),), daemon=True).start()
                while not self.stopping:
                    data = self.proc.stdout.read(self.frame_bytes)
                    if len(data) < self.frame_bytes:
                        break
                    with self.lock:
                        self.frame, self.stamp, self.error = data, time.monotonic(), None
                        self.count += 1
                err = self.proc.stderr.read(400).decode("utf-8", "replace").strip()
                self.error = err.splitlines()[-1] if err else f"capture ended rc={self.proc.poll()}"
            except OSError as error:
                self.error = str(error)
            finally:
                self.close()
            for _ in range(20):                      # retry every 2 s, stay stoppable
                if self.stopping:
                    break
                time.sleep(0.1)

    def close(self):
        proc = self.proc
        if proc and proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=2)
            except subprocess.TimeoutExpired:
                proc.kill()

    def latest(self):
        with self.lock:
            return self.frame, self.stamp, self.count, self.error

    def sharp_pair(self, back):
        """(newest sharp frame, the one closest to `back` seconds before it), or None."""
        with self.lock:
            frames = list(self.sharp)
        if len(frames) < 2:
            return None
        newest = frames[-1]
        earlier = min(frames[:-1], key=lambda item: abs((newest[0] - item[0]) - back))
        return newest, earlier


class Captures:
    """Saves what the camera saw at each detection, for a person to label later.

    One detection = `<id>.json` (what the probe decided) + `<id>.bin` (the frames,
    zlib-compressed, laid out as the json's "blobs" list says). Written by a
    worker thread so the analysis loop never waits on storage; a burst that
    outruns it is dropped, and the oldest captures are pruned past `limit`.
    The frames are pictures of whoever stood at the mirror: they stay on the
    device until fetched and are never published to the UI.
    """

    def __init__(self, directory, limit=300):
        self.directory, self.limit, self.count, self.dropped = directory, limit, 0, 0
        self.pending = queue.Queue(maxsize=6)
        self.worker = threading.Thread(target=self._run, daemon=True)
        self.worker.start()

    def save(self, kind, now, meta, blobs):
        """blobs: [(name, width, height, bytes)]. Returns the capture id, or None if dropped."""
        self.count += 1
        ident = f"{time.strftime('%Y%m%d-%H%M%S', time.localtime(now))}-{self.count:04d}-{kind}"
        record = dict(meta, id=ident, kind=kind, ts=round(now, 2),
                      blobs=[{"name": n, "w": w, "h": h, "bytes": len(b)} for n, w, h, b in blobs])
        try:
            self.pending.put_nowait((ident, record, b"".join(b for _, _, _, b in blobs)))
        except queue.Full:
            self.dropped += 1
            return None
        return ident

    def _run(self):
        while True:
            item = self.pending.get()
            if item is None:
                return
            ident, record, data = item
            try:
                os.makedirs(self.directory, mode=0o700, exist_ok=True)
                with open(os.path.join(self.directory, ident + ".bin"), "wb") as f:
                    f.write(zlib.compress(data, 1))
                write_atomic(os.path.join(self.directory, ident + ".json"), record)   # json last: marks it complete
                names = sorted(n[:-5] for n in os.listdir(self.directory) if n.endswith(".json"))
                for old in names[:max(0, len(names) - self.limit)]:
                    for ext in (".json", ".bin"):
                        try:
                            os.unlink(os.path.join(self.directory, old + ext))
                        except OSError:
                            pass
            except OSError as error:
                print(f"[debug-probe] capture not saved: {error}", file=sys.stderr, flush=True)

    def close(self):
        self.pending.put(None)
        self.worker.join(timeout=5)


def write_atomic(path, record):
    directory = os.path.dirname(path) or "."
    fd, tmp = tempfile.mkstemp(prefix=".debug-", dir=directory)
    try:
        os.fchmod(fd, 0o644)
        with os.fdopen(fd, "w") as f:
            json.dump(record, f, allow_nan=False, separators=(",", ":"))
        os.replace(tmp, path)
    finally:
        if os.path.exists(tmp):
            os.unlink(tmp)


def parse_args(argv=None):
    env = os.environ.get
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--device", default=env("DEBUG_DEVICE", "/dev/video10"))
    p.add_argument("--out", default=env("DEBUG_OUT", "/run/lumenos/ui/debug.json"))
    p.add_argument("--width", type=int, default=int(env("DEBUG_W", "160")), help="scaled width before rotation")
    p.add_argument("--height", type=int, default=int(env("DEBUG_H", "90")))
    p.add_argument("--fps", type=int, default=int(env("DEBUG_FPS", "15")),
                   help="analysis/publish rate; the camera's own rate is measured and reported separately")
    p.add_argument("--rotate", type=int, default=int(env("DEBUG_ROTATE", "270")),
                   help="clockwise degrees that make the sensor image upright (0/90/180/270)")
    p.add_argument("--no-mirror", action="store_true", help="do not flip left/right (default shows a mirror view)")
    p.add_argument("--no-preview", action="store_true", help="publish scalars only, no camera frame")
    p.add_argument("--cell", type=int, default=int(env("DEBUG_CELL", "5")), help="grid cell size in preview pixels")
    p.add_argument("--per-cell", type=float, default=float(env("DEBUG_PERCELL", "10")),
                   help="luma change that marks a cell as changed")
    p.add_argument("--changed-threshold", type=float, default=float(env("DEBUG_CHANGED_PCT", "10")),
                   help="changed-cell %% drawn as the motion line (lumenos-motion default)")
    p.add_argument("--mean-threshold", type=float, default=float(env("DEBUG_MEAN_ABS", "8")),
                   help="mean-abs line (lumenos-presence-cam THRESHOLD)")
    p.add_argument("--policy", default=env("DEBUG_POLICY", "/opt/lumenos/dim/lumenos-dim.py"))
    p.add_argument("--dim-conf", default=env("LUMENOS_DIM_CONF", "/etc/lumenos/dim.conf"))
    p.add_argument("--swipe-travel", type=float, default=float(env("DEBUG_SWIPE_X", "0.25")),
                   help="left/right travel that counts as a swipe, fraction of frame width")
    p.add_argument("--no-arm", action="store_true",
                   help="fire on any swipe-shaped movement, without the raise-and-hold arming gate")
    p.add_argument("--swipe-max-pct", type=float, default=float(env("DEBUG_SWIPE_MAX_PCT", "25")),
                   help="ignore frames with more changed cells than this (a body, not a hand)")
    p.add_argument("--no-palm", action="store_true", help="do not open the sharp stream or check hand shape")
    p.add_argument("--palm-gate", action="store_true",
                   help="only an OPEN PALM arms a swipe (default: the palm verdict is shown but does not gate)")
    p.add_argument("--palm-size", default=env("DEBUG_PALM_SIZE", "640x360"),
                   help="sharp stream size before rotation, WxH (hand shape needs fingers a few pixels apart)")
    p.add_argument("--palm-threshold", type=float, default=float(env("DEBUG_PALM_THRESHOLD", "22")),
                   help="luma change that counts as hand in the silhouette")
    p.add_argument("--palm-back", type=float, default=float(env("DEBUG_PALM_BACK", "2.0")),
                   help="seconds before the hold to take the no-hand reference from")
    p.add_argument("--capture-dir", default=env("DEBUG_CAPTURE_DIR", os.path.expanduser("~/.local/state/lumenos/captures")),
                   help="save the frames behind every hold / palm / swipe detection here, for labelling")
    p.add_argument("--capture-max", type=int, default=int(env("DEBUG_CAPTURE_MAX", "300")),
                   help="keep at most this many captures (oldest pruned)")
    p.add_argument("--no-capture", action="store_true", help="do not save detection frames")
    p.add_argument("--no-sound", action="store_true", help="no audible cues")
    p.add_argument("--volume", type=float, default=float(env("DEBUG_VOLUME", "0.35")),
                   help="cue loudness 0..1 (ready blip, swipe chirp, reject tone)")
    p.add_argument("--feeder-score", default=env("DEBUG_FEEDER_SCORE", "/run/lumenos/presence-score.json"),
                   help="scalar score published by the live presence feeder, if any")
    p.add_argument("--wizard-dir", default=env("DEBUG_WIZARD_DIR", os.path.expanduser("~/lumenos/debug/wizard")),
                   help="drop request.json here to start a wizard; results land in results/")
    p.add_argument("--seconds", type=float, default=float(env("DEBUG_SECONDS", "0")),
                   help="stop after this long (0 = until stopped)")
    args = p.parse_args(argv)
    if args.device != "/dev/video10":
        p.error("debug probe reads the shared camhub loopback /dev/video10 only")
    if not (16 <= args.width <= 320 and 16 <= args.height <= 320 and 1 <= args.fps <= 15 and args.cell >= 2):
        p.error("preview must be 16..320 px, 1..15 fps, cell >= 2")
    return args


def main(argv=None):
    args = parse_args(argv)
    width, height = output_size(args.width, args.height, args.rotate)
    gx, gy = width // args.cell, height // args.cell
    mirror = not args.no_mirror
    try:
        palm_w, palm_h = (int(v) for v in args.palm_size.lower().split("x"))
        if not (160 <= palm_w <= 960 and 90 <= palm_h <= 960):
            raise ValueError
    except ValueError:
        raise SystemExit("--palm-size must be WxH within 160x90 .. 960x960")
    sharp_w, sharp_h = output_size(palm_w, palm_h, args.rotate)
    sharp_fps = 5                                  # shape is judged on a held hand; 5 fps keeps the scaler cheap
    camera = Camera(lambda fd: ffmpeg_command(args.device, args.width, args.height, args.rotate, mirror,
                                              None if args.no_palm else (palm_w, palm_h, sharp_fps, fd)),
                    width * height, 0 if args.no_palm else sharp_w * sharp_h, sharp_keep=int(sharp_fps * 3.5))

    def stop(*_):
        raise SystemExit(0)
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)

    try:
        policy = load_policy(args.policy)
    except Exception as error:
        policy = None
        print(f"[debug-probe] dim policy unavailable: {error}", file=sys.stderr)

    sounds = Sounds(not args.no_sound, max(0.0, min(1.0, args.volume)))
    captures = None if args.no_capture else Captures(args.capture_dir, max(1, args.capture_max))
    clip = collections.deque(maxlen=int(args.fps * 1.6))     # the last ~1.6 s of small frames, for context
    prev_trail = []

    def capture(kind, now, meta, pair, extra=()):
        if not captures:
            return None
        blobs = []
        if pair:
            blobs += [("now", sharp_w, sharp_h, pair[0][1]), ("before", sharp_w, sharp_h, pair[1][1])]
            meta = dict(meta, beforeAgo=round(pair[0][0] - pair[1][0], 2))
        blobs += list(extra)
        frames = list(clip)
        blobs += [(f"clip{i}", width, height, data) for i, (_, data) in enumerate(frames)]
        return captures.save(kind, now, dict(meta, clipT=[round(t - frames[-1][0], 3) for t, _ in frames] if frames else [],
                                             rotate=args.rotate, mirror=mirror, palmThreshold=args.palm_threshold,
                                             changedPct=scores["changed_pct"]), blobs)
    log = EventLog()
    log.add(f"probe start {width}x{height}@{args.fps} rotate={args.rotate} mirror={mirror}")
    camera.start()
    period = 1.0 / args.fps
    started = time.monotonic()
    previous_cells, seen, units, units_at = None, 0, {}, 0.0
    analysed, source_seen, source_rate = 0, 0, 0.0
    scores = {"changed_pct": None, "mean_abs": None, "shift": None, "mask": ""}
    luma, recent, frames_at, frames_seen, rate = None, collections.deque(maxlen=args.fps * 10), started, 0, 0.0
    in_motion = False
    swipes = SwipeTracker(travel_x=args.swipe_travel, max_pct=args.swipe_max_pct, arm=not args.no_arm)
    last_signal = None
    palm, palm_at, palm_now, palm_ref = None, 0.0, None, None
    wizard, wizard_view, wizard_shown_until = None, None, 0.0
    request_path = os.path.join(args.wizard_dir, "request.json")
    results_dir = os.path.join(args.wizard_dir, "results")
    try:
        while True:
            tick = time.monotonic()
            now = time.time()
            frame, stamp, count, cam_error = camera.latest()
            fresh = frame is not None and tick - stamp < 2.0
            signal_now, new_frame = None, False
            if os.path.exists(request_path):             # a wizard script was dropped in
                try:
                    spec = load_wizard(request_path)
                    if spec.get("cancel"):
                        if wizard:
                            wizard.cancel()
                            log.add("wizard cancelled", now)
                    elif wizard and not wizard.done:
                        log.add("wizard request ignored: one is already running", now)
                    else:
                        wizard = Wizard(spec, tick, can_wait=swipes.arm)
                        log.add(f"wizard start: {spec['title']} ({len(spec['steps'])} steps)", now)
                except (OSError, ValueError) as error:
                    log.add(f"wizard rejected: {error}", now)
                finally:
                    try:
                        os.unlink(request_path)
                    except OSError:
                        pass
            if fresh and count != seen:
                new_frame = True
                seen = count
                analysed += 1
                cells = cell_means(frame, width, height, gx, gy)
                scores = motion_scores(cells, previous_cells, args.per_cell)
                previous_cells = cells
                luma = round(sum(cells) / len(cells), 1)
                clip.append((stamp, frame))
                signal_now = swipes.update(stamp, scores["mask"], gx, gy)
                trail_now = [[round(x, 3), round(y, 3)] for _, x, y in swipes.trail]
                palm_now = None
                if swipes.just_held:
                    # Look at the shape of what is being held up: the sharp patch around it
                    # now, against the same patch before the hand was raised. A raise takes a
                    # fresh "before"; a hand that only changed shape in place reuses the last one.
                    pair = None if args.no_palm else camera.sharp_pair(args.palm_back)
                    verdict = None
                    if pair and swipes.just_armed:
                        cx, ty = swipes.armed_at[0] * sharp_w, swipes.armed_at[1] * sharp_h
                        box = (int(cx - 0.16 * sharp_w), int(ty - 0.08 * sharp_h), int(0.32 * sharp_w), int(0.26 * sharp_h))
                        before, x0, y0, cw, ch = crop(pair[1][1], sharp_w, sharp_h, *box)
                        palm_ref = (before, (x0, y0, cw, ch), tick)
                    if palm_ref and not (palm_ref[1][0] <= swipes.held_at[0] * sharp_w <= palm_ref[1][0] + palm_ref[1][2]
                                         and palm_ref[1][1] - 0.05 * sharp_h <= swipes.held_at[1] * sharp_h <= palm_ref[1][1] + palm_ref[1][3]):
                        palm_ref = None                   # held somewhere else: the old patch says nothing about it
                    if pair and palm_ref and tick - palm_ref[2] <= 45:
                        before, box, _ = palm_ref
                        rows = crop(pair[0][1], sharp_w, sharp_h, *box)[0]
                        mask = clean_mask(silhouette(rows, before, args.palm_threshold))
                        verdict = dict(palm_score(mask), w=box[2], h=box[3], ts=round(now, 2),
                                       mask=base64.b64encode(b"".join(mask)).decode("ascii"))
                        palm, palm_at, palm_now = verdict, tick, verdict
                        if wizard:
                            wizard.attach("palm", dict({k: v for k, v in verdict.items() if k != "mask"},
                                                       armed=swipes.just_armed,
                                                       now=base64.b64encode(b"".join(rows)).decode("ascii"),
                                                       before=base64.b64encode(b"".join(before)).decode("ascii")))
                    where = f" at x={swipes.held_at[0]:.2f} y={swipes.held_at[1]:.2f}"
                    saved = capture("hold", now, {
                        "armed": swipes.just_armed, "heldAt": swipes.held_at, "palmGate": args.palm_gate,
                        "box": list(palm_ref[1]) if verdict else None, "trail": prev_trail,
                        "verdict": None if verdict is None else {k: v for k, v in verdict.items() if k != "mask"},
                    }, pair, [("ref", palm_ref[1][2], palm_ref[1][3], b"".join(palm_ref[0]))] if verdict else ())
                    where += f" [{saved}]" if saved else ""
                    if verdict is None:
                        if swipes.just_armed:
                            log.add("hand held still: armed, swipe now", now)
                    elif not swipes.just_armed:
                        log.add(f"held shape: {'OPEN PALM' if verdict['open'] else 'not a palm'} "
                                f"({verdict['fingers']} fingertips){where}", now)
                    elif verdict["open"]:
                        log.add(f"OPEN PALM ({verdict['fingers']} fingertips): armed, swipe now{where}", now)
                    elif args.palm_gate:
                        sounds.play("reject")
                        swipes.reject(stamp)
                        log.add(f"held, but not an open palm ({verdict['why']}): ignored", now)
                    else:
                        log.add(f"hand held still: armed (not read as open palm: {verdict['why']}){where}", now)
                if swipes.just_armed:                     # still armed after the shape check
                    sounds.play("ready")
                if signal_now:
                    sounds.play("signal")
                    last_signal = dict(signal_now, ts=round(now, 2))
                    log.add(f"hand signal {signal_now['dir'].upper()} (dx {signal_now['dx']} dy {signal_now['dy']} "
                            f"in {signal_now['ms']} ms, {signal_now['cells']} cells) ending at "
                            f"x={swipes.centroid[0]:.2f} y={swipes.centroid[1]:.2f}"
                            + (lambda saved: f" [{saved}]" if saved else "")(capture(
                                "swipe", now, {"signal": signal_now, "endAt": swipes.centroid, "trail": trail_now or prev_trail,
                                               "armedAt": swipes.armed_at, "palmGate": args.palm_gate},
                                None if args.no_palm else camera.sharp_pair(1.0))), now)
                prev_trail = trail_now or prev_trail
                if scores["changed_pct"] is not None:
                    recent.append(scores["changed_pct"])
                    moving = scores["changed_pct"] >= args.changed_threshold
                    if moving and not in_motion:
                        log.add(f"motion: {scores['changed_pct']}% cells changed (mean-abs {scores['mean_abs']})", now)
                    in_motion = moving
            if tick - frames_at >= 2.0:
                rate = round((analysed - frames_seen) / (tick - frames_at), 1)
                source_rate = round((count - source_seen) / (tick - frames_at), 1)
                frames_at, frames_seen, source_seen = tick, analysed, count
            if tick - units_at >= 2.0:
                units, units_at = unit_states(), tick
                for unit, state in units.items():
                    log.changed("unit:" + unit, state, f"{unit} -> {state}", now)

            backlight = read_backlight()
            if backlight:
                log.changed("bl", (backlight["brightness"], backlight["bl_power"]),
                            f"backlight brightness={backlight['brightness']} "
                            f"power={'on' if backlight['bl_power'] == 0 else 'OFF'}", now)
            decision = policy_snapshot(policy, args.dim_conf, now, tick) if policy else {"ok": False, "error": "policy module not loaded"}
            if decision.get("ok"):
                log.changed("mode", decision["mode"], f"dim policy -> {decision['mode'].upper()} ({decision['status']})", now)
            pfile = decision.get("presenceFile", "/run/lumenos/presence")
            hfile = decision.get("heartbeatFile", "/run/lumenos/presence-health")
            last_motion, heartbeat = read_scalar(pfile), read_scalar(hfile)
            if last_motion is not None:
                log.changed("presence", last_motion, "presence file updated (feeder saw motion)", now)

            if wizard:
                sample = None
                if new_frame:
                    feeder_now = read_json(args.feeder_score) or {}
                    sample = {"changedPct": scores["changed_pct"], "meanAbs": scores["mean_abs"], "luma": luma,
                              "cells": swipes.cells, "feederScore": feeder_now.get("score"),
                              "tipX": swipes.centroid[0] if swipes.centroid else None,
                              "tipY": swipes.centroid[1] if swipes.centroid else None,
                              "palm": None if palm_now is None else int(palm_now["open"]),
                              "palmFingers": None if palm_now is None else palm_now["fingers"],
                              "brightness": backlight["brightness"] if backlight else None,
                              "presenceAge": decision.get("presenceAge")}
                palm_now = None if not new_frame else palm_now
                wizard.update(tick, sample, signal_now["dir"] if signal_now else None,
                              new_frame and swipes.just_armed, frame if fresh else None, (width, height))
                if wizard.wants_full_snapshot:           # one full-resolution upright frame, off the hot path
                    os.makedirs(results_dir, exist_ok=True)
                    name = f"{wizard.spec['id']}-{wizard.wants_full_snapshot}-{int(now)}.png"
                    wizard.snapshot["file"] = name
                    subprocess.Popen(["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-y", "-f", "v4l2",
                                      "-i", args.device, "-frames:v", "1", "-vf",
                                      ",".join(ROTATE_FILTERS[args.rotate] + (["hflip"] if mirror else [])) or "null",
                                      os.path.join(results_dir, name)],
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                    wizard.wants_full_snapshot = None
                wizard_view = wizard.view(tick)
                if wizard.done:
                    result = wizard.result()
                    os.makedirs(results_dir, exist_ok=True)
                    name = f"{result['id']}-{time.strftime('%Y%m%d-%H%M%S', time.localtime(now))}.json"
                    write_atomic(os.path.join(results_dir, name), result)
                    write_atomic(os.path.join(args.wizard_dir, "latest.json"), dict(result, file=name))
                    log.add(("wizard cancelled (nobody started it)" if result["cancelled"] and not result["completed"] else "wizard done")
                            + f": {result['passed']} passed, {result['failed']} failed -> {name}", now)
                    wizard, wizard_shown_until = None, tick + 30
            elif wizard_view and tick > wizard_shown_until:
                wizard_view = None
            record = {
                "api": 1, "ts": round(now, 2), "uptime": round(tick - started, 1),
                "camera": {"ok": fresh, "device": args.device, "fps": rate, "sourceFps": source_rate, "frames": analysed,
                           "age": None if frame is None else round(tick - stamp, 2), "error": cam_error,
                           "w": width, "h": height, "rotate": args.rotate, "mirror": mirror, "luma": luma},
                "motion": {"gx": gx, "gy": gy, "changedPct": scores["changed_pct"], "meanAbs": scores["mean_abs"],
                           "shift": scores["shift"], "mask": scores["mask"] if fresh else "",
                           "changedThreshold": args.changed_threshold, "meanThreshold": args.mean_threshold,
                           "perCell": args.per_cell, "moving": in_motion and fresh,
                           "recentMax": max(recent) if recent else None,
                           "recentMedian": round(statistics.median(recent), 1) if recent else None},
                "presence": {"lastMotionAge": None if last_motion is None else round(now - last_motion, 1),
                             "heartbeatAge": None if heartbeat is None else round(tick - heartbeat, 1),
                             "feeder": read_json(args.feeder_score)},
                "gesture": {"experimental": True, "centroid": swipes.centroid if fresh else None,
                            "cells": swipes.cells, "locked": swipes.locked, "flickerCells": swipes.hot,
                            "gate": swipes.arm, "armed": swipes.arm and stamp <= swipes.armed_until,
                            "armedFor": round(max(0.0, swipes.armed_until - stamp), 1) if swipes.arm else None,
                            "armedAt": swipes.armed_at,
                            "restFor": round(max(0.0, swipes.rest_until - stamp), 1),
                            "palmGate": args.palm_gate, "palmEnabled": not args.no_palm,
                            # shape verdict; the silhouette itself is only sent for a few seconds
                            "palm": None if palm is None else {k: v for k, v in palm.items() if k != "mask" or tick - palm_at < 6},
                            "trail": [[round(x, 3), round(y, 3)] for _, x, y in swipes.trail],
                            "last": last_signal, "travelX": swipes.travel_x, "travelY": swipes.travel_y},
                "wizard": wizard_view,
                "policy": decision, "backlight": backlight, "units": units,
                "sensors": {"motion": read_json("/run/lumenos/motion.json"), "light": read_json("/run/lumenos/light.json")},
                "events": list(log.items)[-12:],
            }
            if fresh and not args.no_preview:
                record["frame"] = base64.b64encode(frame).decode("ascii")
            write_atomic(args.out, record)
            if args.seconds and tick - started >= args.seconds:
                break
            time.sleep(max(0.02, period - (time.monotonic() - tick)))
    finally:
        camera.stopping = True
        camera.close()
        sounds.close()
        if captures:
            captures.close()
        try:
            os.unlink(args.out)
        except OSError:
            pass
        print("[debug-probe] stopped; debug snapshot removed", flush=True)


if __name__ == "__main__":
    main()
