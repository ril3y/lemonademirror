#!/usr/bin/env python3
"""label-captures — label what the mirror's debug probe detected, in a browser.

The probe saves the camera frames behind every hold / palm / swipe detection
(see Captures in services/lumenos-debug/lumenos-debug-probe.py). This serves a
small page that shows them one at a time and records what was REALLY there,
so the detector's rules can be tuned against truth instead of guesses.

  scripts/debug/label-captures.py serve    serve the labelling page (prints the URL)
  scripts/debug/label-captures.py report   score the detector against the labels so far

Labels live in <dir>/labels.json. The captures are pictures of whoever stood at
the mirror: the page is only reachable with the random token in its URL, and
nothing leaves this machine. Stdlib only.

Environment: CAPTURES_OUT (default ~/.local/state/lumenos/captures),
LABEL_BIND (default 0.0.0.0), LABEL_PORT (default 8790).
"""
import argparse
import base64
import http.server
import importlib.machinery
import importlib.util
import json
import os
import secrets
import socket
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
HOLD_LABELS = ("palm", "hand", "none", "empty", "unsure")   # open palm / hand, not open / person, no raised hand / no person
SWIPE_LABELS = ("yes", "wrong", "no", "empty", "unsure")   # real swipe that way / another way / person, no swipe / no person


def load_probe():
    loader = importlib.machinery.SourceFileLoader("probe", str(REPO / "services/lumenos-debug/lumenos-debug-probe.py"))
    spec = importlib.util.spec_from_loader("probe", loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


def capture_ids(directory):
    return sorted(p.stem for p in Path(directory).glob("*.json") if p.name != "labels.json" and p.with_suffix(".bin").exists())


def read_capture(directory, ident):
    """(meta, {blob name: (w, h, bytes)})."""
    meta = json.loads((Path(directory) / f"{ident}.json").read_text())
    data = zlib.decompress((Path(directory) / f"{ident}.bin").read_bytes())
    blobs, offset = {}, 0
    for blob in meta["blobs"]:
        blobs[blob["name"]] = (blob["w"], blob["h"], data[offset:offset + blob["bytes"]])
        offset += blob["bytes"]
    return meta, blobs


def read_labels(directory):
    try:
        return json.loads((Path(directory) / "labels.json").read_text())
    except (OSError, ValueError):
        return {}


def write_labels(directory, labels):
    fd, tmp = tempfile.mkstemp(prefix=".labels-", dir=directory)
    with os.fdopen(fd, "w") as f:
        json.dump(labels, f, indent=1, sort_keys=True)
    os.replace(tmp, Path(directory) / "labels.json")


def png_url(width, height, data, scale=1):
    """A grayscale frame as a PNG data: URL. Plain <img> works in every browser,
    including ones that block or scramble canvas pixel drawing."""
    if scale != 1:
        data = bytes(min(255, v * scale) for v in data)
    rows = b"".join(b"\0" + data[y * width:(y + 1) * width] for y in range(height))
    chunk = lambda kind, body: struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(rows, 3)) + chunk(b"IEND", b""))
    return {"w": width, "h": height, "src": "data:image/png;base64," + base64.b64encode(png).decode("ascii")}


def silhouette_of(probe, meta, blobs):
    """The cleaned hand silhouette the detector judged, recomputed from the saved frames."""
    if not meta.get("box") or "now" not in blobs or "ref" not in blobs:
        return None
    width, height, now = blobs["now"]
    x0, y0, cw, ch = meta["box"]
    rows = probe.crop(now, width, height, x0, y0, cw, ch)[0]
    ref = blobs["ref"][2]
    before = [ref[y * cw:(y + 1) * cw] for y in range(ch)]
    return probe.clean_mask(probe.silhouette(rows, before, meta.get("palmThreshold", 22)))


def summary(meta):
    if meta["kind"] == "swipe":
        return f"swipe {meta['signal']['dir'].upper()}"
    verdict = meta.get("verdict")
    shape = "no shape check" if verdict is None else ("OPEN PALM" if verdict["open"] else "not a palm")
    return ("armed" if meta.get("armed") else "held") + f" · {shape}"


def report(directory):
    probe, labels = load_probe(), read_labels(directory)
    holds = {k: [0, 0] for k in HOLD_LABELS[:4]}      # label -> [said open palm, said not]
    armed = {k: [0, 0] for k in HOLD_LABELS[:4]}      # label -> [armed, not armed]
    swipes = {"yes": 0, "wrong": 0, "no": 0, "empty": 0}
    fresh = {k: [0, 0] for k in HOLD_LABELS[:4]}      # same, with today's code replayed on the frames
    for ident in capture_ids(directory):
        label = labels.get(ident, {}).get("label")
        if not label or label == "unsure":
            continue
        meta, blobs = read_capture(directory, ident)
        if meta["kind"] == "swipe":
            swipes[label] += 1
            continue
        armed[label][0 if meta.get("armed") else 1] += 1
        if meta.get("verdict") is not None:
            holds[label][0 if meta["verdict"]["open"] else 1] += 1
            mask = silhouette_of(probe, meta, blobs)
            if mask:
                fresh[label][0 if probe.palm_score(mask)["open"] else 1] += 1
    total = len(capture_ids(directory))
    print(f"{directory}: {total} captures, {sum(1 for v in labels.values() if v.get('label'))} labelled\n")
    names = {"palm": "open palm", "hand": "hand, not open", "none": "person, no hand", "empty": "no person at all"}
    for title, table, cols in (("Shape check when it was captured", holds, ("said OPEN PALM", "said not")),
                               ("Shape check replayed with the current code", fresh, ("says OPEN PALM", "says not")),
                               ("Arming (ready blip)", armed, ("armed", "did not arm"))):
        print(title)
        print(f"  {'really was':<16}{cols[0]:>16}{cols[1]:>14}")
        for key in HOLD_LABELS[:4]:
            print(f"  {names[key]:<16}{table[key][0]:>16}{table[key][1]:>14}")
        print()
    fired = sum(swipes.values())
    print(f"Swipes fired: {fired}  real {swipes['yes']}  wrong direction {swipes['wrong']}  person but no swipe {swipes['no']}  no person at all {swipes['empty']}")


class Handler(http.server.BaseHTTPRequestHandler):
    directory = token = probe = fetch = None

    def log_message(self, *_):
        pass

    def send(self, code, body, kind="application/json"):
        data = body if isinstance(body, bytes) else json.dumps(body, separators=(",", ":")).encode()
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("Referrer-Policy", "no-referrer")
        self.end_headers()
        self.wfile.write(data)

    def route(self):
        parts = self.path.split("?")[0].strip("/").split("/")
        if not parts or not secrets.compare_digest(parts[0], self.token):
            self.send(404, {"error": "not found"})
            return None
        return parts[1:]

    def do_GET(self):
        parts = self.route()
        if parts is None:
            return
        if not parts and not self.path.split("?")[0].endswith("/"):      # relative api/ links need the slash
            self.send_response(301); self.send_header("Location", f"/{self.token}/"); self.end_headers()
        elif not parts or parts == [""]:
            self.send(200, (Path(__file__).with_suffix(".html")).read_bytes(), "text/html; charset=utf-8")
        elif parts == ["api", "list"]:
            labels, items = read_labels(self.directory), []
            for ident in capture_ids(self.directory):
                try:
                    meta = json.loads((Path(self.directory) / f"{ident}.json").read_text())
                except (OSError, ValueError):
                    continue
                items.append({"id": ident, "kind": meta["kind"], "ts": meta["ts"], "summary": summary(meta),
                              "label": labels.get(ident, {}).get("label")})
            self.send(200, {"items": items, "canFetch": bool(self.fetch)})
        elif len(parts) == 3 and parts[:2] == ["api", "item"] and parts[2] in capture_ids(self.directory):
            meta, blobs = read_capture(self.directory, parts[2])
            mask = silhouette_of(self.probe, meta, blobs)
            image = lambda name: png_url(*blobs[name]) if name in blobs else None
            clip = sorted((k for k in blobs if k.startswith("clip")), key=lambda k: int(k[4:]))
            self.send(200, {
                "meta": meta, "summary": summary(meta), "label": read_labels(self.directory).get(parts[2], {}),
                "now": image("now"), "before": image("before"),
                "mask": None if not mask else png_url(len(mask[0]), len(mask), b"".join(mask), 255),
                "clip": [image(k) for k in clip]})
        else:
            self.send(404, {"error": "not found"})

    def do_POST(self):
        parts = self.route()
        if parts is None:
            return
        try:
            body = json.loads(self.rfile.read(min(int(self.headers.get("Content-Length", "0")), 4096)) or b"{}")
        except ValueError:
            return self.send(400, {"error": "bad json"})
        if parts == ["api", "label"]:
            ident, label = body.get("id"), body.get("label")
            if ident not in capture_ids(self.directory):
                return self.send(404, {"error": "no such capture"})
            allowed = SWIPE_LABELS if ident.endswith("-swipe") else HOLD_LABELS
            labels = read_labels(self.directory)
            if label is None:
                labels.pop(ident, None)
            elif label in allowed:
                labels[ident] = {"label": label, "note": str(body.get("note", ""))[:200]}
            else:
                return self.send(400, {"error": f"label must be one of {allowed}"})
            write_labels(self.directory, labels)
            self.send(200, {"ok": True})
        elif parts == ["api", "fetch"] and self.fetch:
            done = subprocess.run(self.fetch, capture_output=True, text=True, timeout=180)
            self.send(200, {"ok": done.returncode == 0, "out": (done.stdout + done.stderr)[-400:]})
        else:
            self.send(404, {"error": "not found"})


def lan_address():
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.connect(("192.168.1.1", 9))
            return s.getsockname()[0]
    except OSError:
        return "127.0.0.1"


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("command", choices=("serve", "report"))
    p.add_argument("--dir", default=os.environ.get("CAPTURES_OUT", os.path.expanduser("~/.local/state/lumenos/captures")))
    p.add_argument("--bind", default=os.environ.get("LABEL_BIND", "0.0.0.0"))
    p.add_argument("--port", type=int, default=int(os.environ.get("LABEL_PORT", "8790")))
    p.add_argument("--no-fetch", action="store_true", help="hide the page's 'fetch new from mirror' button")
    args = p.parse_args(argv)
    os.makedirs(args.dir, mode=0o700, exist_ok=True)
    if args.command == "report":
        return report(args.dir)
    token_file = Path(args.dir) / ".label-token"            # stable across restarts so a bookmarked URL keeps working
    if not token_file.exists():
        token_file.write_text(secrets.token_urlsafe(18))
        token_file.chmod(0o600)
    Handler.directory, Handler.token, Handler.probe = args.dir, token_file.read_text().strip(), load_probe()
    Handler.fetch = None if args.no_fetch else [str(REPO / "scripts/debug/mirror-debug.sh"), "captures"]
    server = http.server.ThreadingHTTPServer((args.bind, args.port), Handler)
    host = lan_address() if args.bind == "0.0.0.0" else args.bind
    print(f"label page: http://{host}:{args.port}/{Handler.token}/   ({len(capture_ids(args.dir))} captures in {args.dir})", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    sys.exit(main())
