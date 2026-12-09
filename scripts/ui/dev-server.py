#!/usr/bin/env python3
"""dev-server — static page server for a development mirror's kiosk.

Same as `python3 -m http.server`, plus `Cache-Control: no-cache` on every reply so the
kiosk browser revalidates each file. Without it WPE WebKit guesses a freshness lifetime
from Last-Modified and keeps running old scripts after a deploy, with no request at all.

  dev-server.py [PORT] [DIRECTORY]      default 8080, current directory; binds 127.0.0.1
"""
import functools
import sys
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer


class Handler(SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()


if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
    directory = sys.argv[2] if len(sys.argv) > 2 else "."
    ThreadingHTTPServer(("127.0.0.1", port), functools.partial(Handler, directory=directory)).serve_forever()
