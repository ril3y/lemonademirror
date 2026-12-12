#!/usr/bin/env python3
"""lumenos-push — let other services on the LAN put text on the mirror.

A card is a title plus a Markdown body (headings, lists, tables, code, quotes).
Services push cards over HTTP; this writes them to cards.json, which the UI polls
and renders. The UI turns the Markdown into DOM nodes itself and never treats
pushed text as HTML, so a card cannot run script on the mirror.

API (every request needs `Authorization: Bearer <token>`):

  POST   /v1/cards            create or replace a card. JSON body:
                                {"id": "build", "title": "CI", "markdown": "| a | b |\\n|---|---|\\n| 1 | 2 |",
                                 "ttlSec": 3600, "priority": 0,
                                 "image": "data:image/png;base64,..."}
                              or a raw Markdown body (Content-Type: text/markdown) with
                              ?id=&title=&ttlSec=&priority= in the URL.
                              id: 1-64 of A-Z a-z 0-9 . _ -  (omitted = a random one, returned).
                              ttlSec: seconds until the card removes itself; default 3600,
                              max 604800, null = stays until deleted. priority: -9..9, higher first.
                              image (JSON only, optional): a PNG, JPEG, WebP or GIF as a base64
                              data URL, up to 256 KB; shown beside the title, e.g. a team logo.
                              It is saved under card-assets/ and removed with the card.
                              thumbs (JSON only, optional): up to 16 small pictures, each a data URL
                              as for image but up to 96 KB. The Markdown places picture N with
                              ![](thumb:N), e.g. beside a headline. Saved under card-assets/<id>.thumbs/.
  PUT    /v1/cards/<id>       same as POST with that id
  GET    /v1/cards            the cards now showing
  DELETE /v1/cards/<id>       remove one
  DELETE /v1/cards            remove all

Replies are JSON: {"ok": true, ...} or {"ok": false, "error": "..."}.

Limits: request body up to 512 KB, Markdown up to 16 KB, title up to 120 characters, 12 cards (the oldest
low-priority card is dropped to make room).

Token: the first line of PUSH_TOKEN_FILE (default /etc/lumenos/push-token), at
least 16 characters. No token file means the service refuses to start; there is
no unauthenticated mode. Traffic is plain HTTP, so use it on a trusted LAN only.

Env: PUSH_BIND (0.0.0.0) PUSH_PORT (8788) PUSH_TOKEN_FILE CARDS_OUT (./cards.json)
"""
import base64
import hmac
import json
import os
import re
import secrets
import sys
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
MAX_BODY = 512 * 1024
MAX_IMAGE = 256 * 1024
MAX_THUMB = 96 * 1024
MAX_THUMBS = 16
IMAGE_RE = re.compile(r"data:image/(png|jpeg|webp|gif);base64,([A-Za-z0-9+/]+={0,2})")
IMAGE_MAGIC = {"png": (b"\x89PNG\r\n\x1a\n",), "jpeg": (b"\xff\xd8\xff",), "gif": (b"GIF87a", b"GIF89a"), "webp": (b"RIFF",)}
IMAGE_EXT = {"png": "png", "jpeg": "jpg", "webp": "webp", "gif": "gif"}
MAX_MARKDOWN = 16 * 1024
MAX_TITLE = 120
ASSETS = "card-assets"
MAX_CARDS = 12
DEFAULT_TTL = 3600
MAX_TTL = 7 * 86400
ID_RE = re.compile(r"[A-Za-z0-9._-]{1,64}")


class Refused(Exception):
    def __init__(self, status, message):
        super().__init__(message)
        self.status = status


def read_token(path):
    with open(path) as f:
        token = f.readline().strip()
    if len(token) < 16:
        raise ValueError("push token must be at least 16 characters")
    return token


def decode_image(value, limit=MAX_IMAGE):
    """A base64 image data URL -> (file extension, bytes). Raster formats only, checked by signature."""
    match = IMAGE_RE.fullmatch(value) if isinstance(value, str) else None
    if not match:
        raise Refused(400, "image must be a base64 data URL of a PNG, JPEG, WebP or GIF")
    try:
        data = base64.b64decode(match[2], validate=True)
    except ValueError:
        raise Refused(400, "image is not valid base64")
    if len(data) > limit:
        raise Refused(413, f"image is limited to {limit} bytes")
    if not data.startswith(IMAGE_MAGIC[match[1]]) or (match[1] == "webp" and data[8:12] != b"WEBP"):
        raise Refused(400, "image bytes are not the declared format")
    return IMAGE_EXT[match[1]], data


def make_card(fields, now):
    """Validate one pushed card. Returns (stored record, image or None, thumbs); images are (ext, bytes)."""
    if not isinstance(fields, dict):
        raise Refused(400, "body must be a JSON object")
    unknown = set(fields) - {"id", "title", "markdown", "ttlSec", "priority", "image", "thumbs"}
    if unknown:
        raise Refused(400, "unknown field: " + sorted(unknown)[0])
    card_id = fields.get("id") or secrets.token_hex(6)
    if not isinstance(card_id, str) or not ID_RE.fullmatch(card_id):
        raise Refused(400, "id must be 1-64 of A-Z a-z 0-9 . _ -")
    title = fields.get("title", "")
    if not isinstance(title, str) or len(title) > MAX_TITLE or "\n" in title:
        raise Refused(400, f"title must be one line of at most {MAX_TITLE} characters")
    markdown = fields.get("markdown")
    if not isinstance(markdown, str) or not markdown.strip():
        raise Refused(400, "markdown must be a non-empty string")
    if len(markdown.encode("utf-8")) > MAX_MARKDOWN:
        raise Refused(413, f"markdown is limited to {MAX_MARKDOWN} bytes")
    ttl = fields.get("ttlSec", DEFAULT_TTL)
    if ttl is not None and (type(ttl) not in (int, float) or not 1 <= ttl <= MAX_TTL):
        raise Refused(400, f"ttlSec must be 1..{MAX_TTL} or null")
    priority = fields.get("priority", 0)
    if type(priority) is not int or not -9 <= priority <= 9:
        raise Refused(400, "priority must be an integer -9..9")
    image = decode_image(fields["image"]) if fields.get("image") is not None else None
    thumbs = fields.get("thumbs") or []
    if not isinstance(thumbs, list) or len(thumbs) > MAX_THUMBS:
        raise Refused(400, f"thumbs must be a list of at most {MAX_THUMBS} images")
    thumbs = [decode_image(value, MAX_THUMB) for value in thumbs]
    return {"id": card_id, "title": title.strip(), "markdown": markdown, "priority": priority,
            "ts": round(now, 2), "expires": None if ttl is None else round(now + ttl, 2)}, image, thumbs


class Store:
    """The cards on show, kept in one JSON file the UI reads."""
    def __init__(self, path):
        self.path = path
        self.assets = os.path.join(os.path.dirname(path) or ".", ASSETS)
        self.lock = threading.Lock()
        self.cards = {}
        try:
            with open(path) as f:
                for card in json.load(f).get("cards", []):
                    if isinstance(card, dict) and isinstance(card.get("id"), str):
                        self.cards[card["id"]] = card
        except (OSError, ValueError, AttributeError):
            pass

    def _write(self, now):
        ordered = sorted(self.cards.values(), key=lambda c: (-c["priority"], -c["ts"]))
        tmp = self.path + ".tmp"
        with open(tmp, "w") as f:
            json.dump({"ok": True, "ts": round(now, 2), "cards": ordered}, f)
        os.chmod(tmp, 0o644)
        os.replace(tmp, self.path)
        return ordered

    def _drop_image(self, card_id):
        for ext in IMAGE_EXT.values():
            try:
                os.unlink(os.path.join(self.assets, f"{card_id}.{ext}"))
            except OSError:
                pass
        folder = os.path.join(self.assets, f"{card_id}.thumbs")   # ids never contain "/", so this stays inside
        for name in os.listdir(folder) if os.path.isdir(folder) else []:
            try:
                os.unlink(os.path.join(folder, name))
            except OSError:
                pass
        try:
            os.rmdir(folder)
        except OSError:
            pass

    def _save(self, folder, name, data):
        os.makedirs(folder, exist_ok=True)
        tmp = os.path.join(folder, "." + name + ".tmp")
        with open(tmp, "wb") as f:
            f.write(data)
        os.chmod(tmp, 0o644)
        os.replace(tmp, os.path.join(folder, name))

    def _remove(self, card_id):
        self.cards.pop(card_id, None)
        self._drop_image(card_id)

    def _prune(self, now):
        gone = [k for k, c in self.cards.items() if c.get("expires") is not None and c["expires"] <= now]
        for key in gone:
            self._remove(key)
        return bool(gone)

    def list(self, now):
        with self.lock:
            self._prune(now)
            return self._write(now)          # also refreshes ts: the UI's liveness check

    def put(self, card, now, image=None, thumbs=()):
        with self.lock:
            self._prune(now)
            self._drop_image(card["id"])
            if image is not None:
                name = f"{card['id']}.{image[0]}"
                self._save(self.assets, name, image[1])
                card = dict(card, image=f"{ASSETS}/{name}?v={int(now)}")   # ?v= makes a replaced image reload
            if thumbs:
                folder = f"{card['id']}.thumbs"
                for index, (ext, data) in enumerate(thumbs):
                    self._save(os.path.join(self.assets, folder), f"{index}.{ext}", data)
                card = dict(card, thumbs=[f"{ASSETS}/{folder}/{index}.{ext}?v={int(now)}"
                                          for index, (ext, _) in enumerate(thumbs)])
            self.cards[card["id"]] = card
            while len(self.cards) > MAX_CARDS:
                oldest = min((c for c in self.cards.values() if c["id"] != card["id"]),
                             key=lambda c: (c["priority"], c["ts"]))
                self._remove(oldest["id"])
            self._write(now)

    def delete(self, card_id, now):
        with self.lock:
            self._prune(now)
            found = len(self.cards) if card_id is None else int(card_id in self.cards)
            for key in list(self.cards) if card_id is None else [card_id]:
                self._remove(key)
            self._write(now)
            return found


def make_handler(store, token, clock=time.time):
    class Handler(BaseHTTPRequestHandler):
        server_version = "lumenos-push"
        sys_version = ""

        def log_message(self, fmt, *args):       # method, path and status only: never bodies or tokens
            print(f"[push] {self.address_string()} {fmt % args}", flush=True)

        def reply(self, status, payload):
            body = json.dumps(payload).encode()
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def route(self):
            sent = self.headers.get("Authorization", "")
            if not hmac.compare_digest(sent.encode(), ("Bearer " + token).encode()):
                raise Refused(401, "missing or wrong bearer token")
            url = urllib.parse.urlsplit(self.path)
            parts = [urllib.parse.unquote(p) for p in url.path.split("/") if p]
            if parts[:2] != ["v1", "cards"] or len(parts) > 3:
                raise Refused(404, "unknown path; the API is /v1/cards and /v1/cards/<id>")
            card_id = parts[2] if len(parts) == 3 else None
            if card_id is not None and not ID_RE.fullmatch(card_id):
                raise Refused(400, "id must be 1-64 of A-Z a-z 0-9 . _ -")
            return card_id, dict(urllib.parse.parse_qsl(url.query))

        def body_fields(self, query):
            try:
                length = int(self.headers.get("Content-Length", ""))
            except ValueError:
                raise Refused(411, "Content-Length is required")
            if not 0 < length <= MAX_BODY:
                raise Refused(413, f"body must be 1..{MAX_BODY} bytes")
            try:
                text = self.rfile.read(length).decode("utf-8")
            except UnicodeDecodeError:
                raise Refused(400, "body must be UTF-8")
            if self.headers.get("Content-Type", "").split(";")[0].strip().lower() == "application/json":
                try:
                    return json.loads(text)
                except ValueError:
                    raise Refused(400, "body is not valid JSON")
            fields = {"markdown": text}          # raw Markdown; the rest comes from the query string
            for key in ("id", "title"):
                if key in query:
                    fields[key] = query[key]
            for key, convert in (("ttlSec", float), ("priority", int)):
                if key in query:
                    try:
                        fields[key] = None if query[key] == "null" else convert(query[key])
                    except ValueError:
                        raise Refused(400, key + " must be a number")
            return fields

        def handle_request(self, method):
            try:
                card_id, query = self.route()
                now = clock()
                if method == "GET":
                    if card_id is not None:
                        raise Refused(405, "GET /v1/cards lists every card")
                    return self.reply(200, {"ok": True, "cards": store.list(now)})
                if method == "DELETE":
                    return self.reply(200, {"ok": True, "removed": store.delete(card_id, now)})
                if method == "PUT" and card_id is None:
                    raise Refused(405, "PUT needs /v1/cards/<id>")
                if method == "POST" and card_id is not None:
                    raise Refused(405, "POST goes to /v1/cards")
                fields = self.body_fields(query)
                if card_id is not None and isinstance(fields, dict):
                    fields["id"] = card_id
                card, image, thumbs = make_card(fields, now)
                store.put(card, now, image, thumbs)
                return self.reply(200, {"ok": True, "id": card["id"], "expires": card["expires"]})
            except Refused as error:
                self.close_connection = True     # an unread body must not be parsed as the next request
                return self.reply(error.status, {"ok": False, "error": str(error)})

        def do_GET(self): self.handle_request("GET")
        def do_POST(self): self.handle_request("POST")
        def do_PUT(self): self.handle_request("PUT")
        def do_DELETE(self): self.handle_request("DELETE")

    return Handler


def main():
    out = os.environ.get("CARDS_OUT", os.path.join(HERE, "cards.json"))
    bind = os.environ.get("PUSH_BIND", "0.0.0.0")
    port = int(os.environ.get("PUSH_PORT", "8788"))
    token = read_token(os.environ.get("PUSH_TOKEN_FILE", "/etc/lumenos/push-token"))
    store = Store(out)
    store.list(time.time())
    server = ThreadingHTTPServer((bind, port), make_handler(store, token))
    server.daemon_threads = True

    def sweep():                                  # expire cards and keep cards.json fresh
        while True:
            time.sleep(20)
            try:
                store.list(time.time())
            except OSError as error:
                print(f"[push] cannot write {out}: {error}", file=sys.stderr, flush=True)
    threading.Thread(target=sweep, daemon=True).start()
    print(f"[push] listening on {bind}:{port} -> {out}", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
