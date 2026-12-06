#!/usr/bin/env python3
"""lumenos-presence-cam — PROVISIONAL motion source for lumenos-dim.

Pulls tiny GRAY8 frames from the camera via GStreamer (which handles whatever the
sensor's native format is), frame-diffs consecutive frames in RAM, and on motion
writes the current epoch to PRESENCE_FILE (atomic rename). Frames are 48x36
grayscale, diffed in memory and never stored.

This is a stopgap so the dimmer works end-to-end today. The planned lumenos-gesture
service is intended to emit the SAME presence signal (PRESENCE_FILE / the gesture
state) and supersede this feeder — at which point this unit is disabled.
"""
import os
import sys
import time
import tempfile
import subprocess

DEV = os.environ.get("DEVICE", "/dev/video0")
W = int(os.environ.get("WIDTH", "48"))
H = int(os.environ.get("HEIGHT", "36"))
FPS = int(os.environ.get("FPS", "5"))
THRESH = float(os.environ.get("THRESHOLD", "8"))        # mean abs per-pixel diff (0-255)
PFILE = os.environ.get("PRESENCE_FILE", "/run/lumenos/presence")
WARMUP = int(os.environ.get("WARMUP_FRAMES", "8"))      # skip AE/AWB settling frames


def write_presence(ts):
    d = os.path.dirname(PFILE) or "."
    try:
        os.makedirs(d, exist_ok=True)
        fd, tmp = tempfile.mkstemp(dir=d)
        with os.fdopen(fd, "w") as f:
            f.write(f"{ts:.3f}\n")
        os.replace(tmp, PFILE)
    except Exception as e:
        print(f"[presence-cam] presence write failed: {e}", file=sys.stderr)


def main():
    pipeline = [
        "gst-launch-1.0", "-q",
        "v4l2src", "device=" + DEV, "!",
        "videoconvert", "!", "videoscale", "!",
        f"video/x-raw,format=GRAY8,width={W},height={H},framerate={FPS}/1", "!",
        "fdsink", "fd=1", "sync=false",
    ]
    fsz = W * H
    print(f"[presence-cam] dev={DEV} {W}x{H}@{FPS}fps thresh={THRESH} -> {PFILE}", flush=True)
    write_presence(time.time())                          # seed: start bright

    proc = subprocess.Popen(pipeline, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    prev = None
    n = 0
    try:
        while True:
            buf = proc.stdout.read(fsz)
            if not buf or len(buf) < fsz:
                print(f"[presence-cam] capture ended (gst rc={proc.poll()})", file=sys.stderr)
                sys.exit(1)
            n += 1
            if n <= WARMUP:
                prev = buf
                continue
            if prev is not None:
                s = 0
                for a, b in zip(buf, prev):
                    d = a - b
                    s += d if d >= 0 else -d
                if (s / fsz) >= THRESH:
                    write_presence(time.time())
            prev = buf
    finally:
        try:
            proc.terminate()
        except Exception:
            pass


if __name__ == "__main__":
    main()
