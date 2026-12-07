#!/usr/bin/env python3
"""lumenos-presence-cam — PROVISIONAL motion source for lumenos-dim.

Pulls tiny GRAY8 frames from the camera via GStreamer (which handles whatever the
sensor's native format is), frame-diffs consecutive frames in RAM, and on motion
writes the current epoch to PRESENCE_FILE (atomic rename). Frames are 48x36
grayscale, diffed in memory and never stored.

Motion score = percent of grid cells whose mean luma changed by more than
PER_CELL after subtracting the frame's median change. A person is a LOCAL change:
the earlier whole-frame mean-abs score sat near 0.3 on a still scene and a wave
moved it nowhere near its threshold of 8, while a uniform auto-exposure step
could. The median subtraction cancels the uniform step; the cell count keeps the
local movement. THRESHOLD is PROVISIONAL until qualified against a labelled
still/wave run on the unit (watch it with the debug overlay).

SCORE_FILE gets the latest scalar score each frame so the on-glass debug overlay
can show what THIS feeder sees. It is diagnostics only; nothing may act on it.

This is a stopgap so the dimmer works end-to-end today. The planned lumenos-gesture
service is intended to emit the SAME presence signal (PRESENCE_FILE / the gesture
state) and supersede this feeder — at which point this unit is disabled.
"""
import json
import os
import statistics
import sys
import time
import tempfile
import subprocess
import signal

# Default to the SHARED camera loopback (camhub's output), never the raw sensor
# /dev/video0 — camhub is the sole producer of the sensor; opening video0 here
# would seize it. Another node needs a separately qualified ownership profile.
DEV = os.environ.get("DEVICE", "/dev/video10")
W = int(os.environ.get("WIDTH", "48"))
H = int(os.environ.get("HEIGHT", "36"))
FPS = int(os.environ.get("FPS", "5"))
THRESH = float(os.environ.get("THRESHOLD", "3"))        # % of cells changed => motion (PROVISIONAL)
PER_CELL = float(os.environ.get("PER_CELL", "10"))      # cell-mean luma change (0-255) that counts
CELL = int(os.environ.get("CELL", "3"))                 # cell edge in frame pixels
SFILE = os.environ.get("SCORE_FILE", "/run/lumenos/presence-score.json")
PFILE = os.environ.get("PRESENCE_FILE", "/run/lumenos/presence")
HFILE = os.environ.get("SOURCE_HEARTBEAT_FILE", "/run/lumenos/presence-health")
WARMUP = int(os.environ.get("WARMUP_FRAMES", "8"))      # skip AE/AWB settling frames


def cell_means(frame, width, height, cell):
    """Mean luma per cell, row-major; block means reject single-pixel noise."""
    gx, gy = width // cell, height // cell
    if len(frame) != width * height or gx < 1 or gy < 1:
        raise ValueError('frame/cell size mismatch')
    out = []
    for row in range(gy):
        rows = range(row * cell, (row + 1) * cell)
        for col in range(gx):
            x0 = col * cell
            out.append(sum(sum(frame[y * width + x0:y * width + x0 + cell]) for y in rows) / (cell * cell))
    return out


def changed_pct(cells, previous, per_cell):
    """Percent of cells that moved more than per_cell beyond the median change."""
    if len(cells) != len(previous) or not cells:
        raise ValueError('cell grids differ')
    delta = [c - p for c, p in zip(cells, previous)]
    shift = statistics.median(delta)
    return 100.0 * sum(1 for d in delta if abs(d - shift) > per_cell) / len(delta)


def write_presence(ts,path=PFILE,text=None):
    d = os.path.dirname(path) or "."
    tmp=None
    try:
        os.makedirs(d, exist_ok=True)
        fd, tmp = tempfile.mkstemp(dir=d)
        # Root daemon writes; the unprivileged UI policy worker reads these
        # scalar-only values. Never grant it write access to the shared root.
        os.fchmod(fd, 0o644)
        with os.fdopen(fd, "w") as f:
            f.write(f"{ts:.3f}\n" if text is None else text)
        os.replace(tmp, path)
        return True
    except Exception as e:
        print(f"[presence-cam] presence write failed: {e}", file=sys.stderr)
        return False
    finally:
        if tmp and os.path.exists(tmp):os.unlink(tmp)


def main():
    if DEV!='/dev/video10':raise ValueError('provisional feeder requires camhub loopback /dev/video10')
    def stop(*_):raise SystemExit(0)
    signal.signal(signal.SIGTERM,stop);signal.signal(signal.SIGINT,stop)
    pipeline = [
        "gst-launch-1.0", "-q",
        "v4l2src", "device=" + DEV, "!",
        "videoconvert", "!", "videoscale", "!", "videorate", "drop-only=true", "!",
        f"video/x-raw,format=GRAY8,width={W},height={H},framerate={FPS}/1", "!",
        "fdsink", "fd=1", "sync=false",
    ]
    fsz = W * H
    print(f"[presence-cam] dev={DEV} {W}x{H}@{FPS}fps changed-cells>={THRESH}% per-cell>{PER_CELL} -> {PFILE}", flush=True)
    if not write_presence(time.time()):                  # seed: start bright
        raise RuntimeError('cannot publish initial presence')

    proc = subprocess.Popen(pipeline, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    prev = None
    n = 0
    score_ok = True
    try:
        while True:
            buf = proc.stdout.read(fsz)
            if not buf or len(buf) < fsz:
                print(f"[presence-cam] capture ended (gst rc={proc.poll()})", file=sys.stderr)
                sys.exit(1)
            if not write_presence(time.monotonic(),HFILE):
                raise RuntimeError('cannot publish presence health')
            n += 1
            cells = cell_means(buf, W, H, CELL)
            if n <= WARMUP:
                prev = cells
                continue
            score = changed_pct(cells, prev, PER_CELL)
            prev = cells
            moving = score >= THRESH
            if moving and not write_presence(time.time()):
                raise RuntimeError('cannot publish motion')
            if score_ok:                                 # diagnostics must never stop the feeder
                score_ok = write_presence(0, SFILE, json.dumps({
                    "score": round(score, 1), "threshold": THRESH, "perCell": PER_CELL,
                    "metric": "changed-cell-pct", "motion": moving, "ts": round(time.time(), 2)}) + "\n")
    finally:
        try:
            proc.terminate()
            try:proc.wait(timeout=2)
            except subprocess.TimeoutExpired:proc.kill();proc.wait(timeout=2)
        finally:
            for stale in (HFILE, SFILE):
                try:os.unlink(stale)
                except FileNotFoundError:pass


if __name__ == "__main__":
    main()
