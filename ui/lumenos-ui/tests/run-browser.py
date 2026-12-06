#!/usr/bin/env python3
"""Headless host DOM tests. No GPU, target, camera, weather or LLM producer."""
import argparse
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import threading
import urllib.parse

REPO = Path(__file__).resolve().parents[3]


class OfflineFiles(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(REPO), **kwargs)

    def log_message(self, *args):
        pass

    def do_GET(self):
        name = urllib.parse.urlsplit(self.path).path.rsplit('/', 1)[-1]
        if name in ('state.json', 'conditions.json', 'brief.json'):
            self.send_error(404, 'Offline fixture: producers not started')
        else:
            super().do_GET()

    def end_headers(self):
        # A browser preview must not fetch models/CDNs or services in this test.
        self.send_header('Content-Security-Policy', "default-src 'self'; script-src 'self' 'unsafe-inline'; "
                         "style-src 'self' 'unsafe-inline'; connect-src 'self'; img-src 'self'; "
                         "media-src 'none'; object-src 'none'")
        super().end_headers()


def run(output):
    browser = shutil.which('chromium') or shutil.which('chromium-browser')
    if not browser:
        raise ValueError('host Chromium required for DOM tests')
    output.mkdir(parents=True, exist_ok=False)
    server = ThreadingHTTPServer(('127.0.0.1', 0), OfflineFiles)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    results = []
    try:
        for page in ('browser', 'home-browser'):
            url = f'http://127.0.0.1:{server.server_address[1]}/ui/lumenos-ui/tests/{page}.html'
            command = [browser, '--headless', '--no-sandbox', '--disable-gpu', '--disable-dev-shm-usage',
                       '--disable-background-networking', '--no-first-run', '--timeout=8000',
                       '--virtual-time-budget=1000', '--dump-dom', url]
            proc = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                    text=True, start_new_session=True)
            try:
                dom, errors = proc.communicate(timeout=15)
            except subprocess.TimeoutExpired:
                os.killpg(proc.pid, signal.SIGKILL)
                dom, errors = proc.communicate()
                raise ValueError('host browser timed out: ' + page)
            (output / (page + '.html')).write_text(dom)
            (output / (page + '.stderr')).write_text(errors)
            match = re.search(r'<output[^>]*data-status="([^"]+)"[^>]*>([^<]*)', dom)
            result = {'fixture': page, 'status': match.group(1) if match else 'missing',
                      'result': match.group(2) if match else 'no DOM result', 'browser_exit': proc.returncode,
                      'target_hardware': False, 'camera_requested': False}
            results.append(result)
            print(json.dumps(result))
            if proc.returncode or result['status'] != 'pass':
                raise ValueError('DOM fixture failed: ' + page)
    finally:
        (output / 'validation.json').write_text(json.dumps(results, indent=2) + '\n')
        server.shutdown()
        server.server_close()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True, help='new directory for browser evidence')
    args = parser.parse_args()
    run(args.output)
