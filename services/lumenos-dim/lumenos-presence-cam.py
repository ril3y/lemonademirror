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
import signal

# Default to the SHARED camera loopback (camhub's output), never the raw sensor
# /dev/video0 — camhub is the sole producer of the sensor; opening video0 here
# would seize it. Another node needs a separately qualified ownership profile.
DEV = os.environ.get("DEVICE", "/dev/video10")
W = int(os.environ.get("WIDTH", "48"))
H = int(os.environ.get("HEIGHT", "36"))
FPS = int(os.environ.get("FPS", "5"))
THRESH = float(os.environ.get("THRESHOLD", "8"))        # mean abs per-pixel diff (0-255)
PFILE = os.environ.get("PRESENCE_FILE", "/run/lumenos/presence")
HFILE = os.environ.get("SOURCE_HEARTBEAT_FILE", "/run/lumenos/presence-health")
WARMUP = int(os.environ.get("WARMUP_FRAMES", "8"))      # skip AE/AWB settling frames


def write_presence(ts,path=PFILE):
    d = os.path.dirname(path) or "."
    tmp=None
    try:
        os.makedirs(d, exist_ok=True)
        fd, tmp = tempfile.mkstemp(dir=d)
        # Root daemon writes; the unprivileged UI policy worker reads these
        # scalar-only values. Never grant it write access to the shared root.
        os.fchmod(fd, 0o644)
        with os.fdopen(fd, "w") as f:
            f.write(f"{ts:.3f}\n")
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
    print(f"[presence-cam] dev={DEV} {W}x{H}@{FPS}fps thresh={THRESH} -> {PFILE}", flush=True)
    if not write_presence(time.time()):                  # seed: start bright
        raise RuntimeError('cannot publish initial presence')

    proc = subprocess.Popen(pipeline, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    prev = None
    n = 0
    try:
        while True:
            buf = proc.stdout.read(fsz)
            if not buf or len(buf) < fsz:
                print(f"[presence-cam] capture ended (gst rc={proc.poll()})", file=sys.stderr)
                sys.exit(1)
            if not write_presence(time.monotonic(),HFILE):
                raise RuntimeError('cannot publish presence health')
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
                    if not write_presence(time.time()):
                        raise RuntimeError('cannot publish motion')
            prev = buf
    finally:
        try:
            proc.terminate()
            try:proc.wait(timeout=2)
            except subprocess.TimeoutExpired:proc.kill();proc.wait(timeout=2)
        finally:
            try:os.unlink(HFILE)
            except FileNotFoundError:pass


if __name__ == "__main__":
    main()
