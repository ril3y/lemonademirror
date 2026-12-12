"""Push API: real HTTP against a loopback server with a temp cards file; no mirror, no network."""
import importlib.machinery
import importlib.util
import json
import tempfile
import threading
import unittest
import urllib.error
import urllib.request
from http.server import ThreadingHTTPServer
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
loader = importlib.machinery.SourceFileLoader('push_api', str(REPO / 'ui/lumenos-ui/lumenos-push.py'))
spec = importlib.util.spec_from_loader('push_api', loader)
PUSH = importlib.util.module_from_spec(spec); loader.exec_module(PUSH)
TOKEN = 'fixture-token-0123456789'


class PushApi(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(); self.addCleanup(self.temp.cleanup)
        self.out = Path(self.temp.name) / 'cards.json'
        self.now = 1000.0
        self.store = PUSH.Store(str(self.out))
        self.server = ThreadingHTTPServer(('127.0.0.1', 0), PUSH.make_handler(self.store, TOKEN, lambda: self.now))
        self.server.daemon_threads = True
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.server_close); self.addCleanup(self.server.shutdown)
        self.base = 'http://127.0.0.1:%d' % self.server.server_address[1]

    def call(self, method, path, body=None, token=TOKEN, kind='application/json'):
        data = None if body is None else (json.dumps(body).encode() if kind == 'application/json' else body.encode())
        headers = {'Content-Type': kind}
        if token:
            headers['Authorization'] = 'Bearer ' + token
        request = urllib.request.Request(self.base + path, data=data, method=method, headers=headers)
        try:
            with urllib.request.urlopen(request, timeout=5) as reply:
                return reply.status, json.loads(reply.read())
        except urllib.error.HTTPError as error:
            return error.code, json.loads(error.read())

    def shown(self):
        return [c['id'] for c in json.loads(self.out.read_text())['cards']]

    def test_token_is_required_for_every_method(self):
        for token in (None, 'wrong-token-0123456789', TOKEN[:-1]):
            for method, path in (('GET', '/v1/cards'), ('POST', '/v1/cards'), ('DELETE', '/v1/cards')):
                status, reply = self.call(method, path, {'markdown': 'x'} if method == 'POST' else None, token=token)
                self.assertEqual((status, reply['ok']), (401, False))
        self.assertFalse(self.out.exists())
        with self.assertRaises(ValueError):
            short = Path(self.temp.name) / 'token'; short.write_text('short\n'); PUSH.read_token(str(short))

    def test_push_replace_list_expire_and_delete(self):
        status, reply = self.call('POST', '/v1/cards', {'id': 'ci', 'title': 'CI', 'markdown': '| a |\n|---|\n| 1 |', 'ttlSec': 60})
        self.assertEqual((status, reply), (200, {'ok': True, 'id': 'ci', 'expires': 1060.0}))
        status, reply = self.call('POST', '/v1/cards?title=Note&priority=5&ttlSec=null', '# hi\n- one', kind='text/markdown')
        self.assertEqual(status, 200); note = reply['id']; self.assertIsNone(reply['expires'])
        self.assertEqual(self.shown(), [note, 'ci'])                       # higher priority first
        self.call('PUT', '/v1/cards/ci', {'markdown': 'new body', 'ttlSec': 60})
        cards = self.call('GET', '/v1/cards')[1]['cards']
        self.assertEqual([(c['id'], c['markdown']) for c in cards], [(note, '# hi\n- one'), ('ci', 'new body')])
        self.now += 61
        self.assertEqual([c['id'] for c in self.call('GET', '/v1/cards')[1]['cards']], [note])   # ci expired
        self.assertEqual(self.call('DELETE', '/v1/cards/' + note)[1], {'ok': True, 'removed': 1})
        self.assertEqual(self.call('DELETE', '/v1/cards/' + note)[1]['removed'], 0)
        self.assertEqual(self.shown(), [])
        self.assertEqual(PUSH.Store(str(self.out)).cards, {})              # the file is the store

    def test_bad_requests_change_nothing(self):
        big = 'x' * (PUSH.MAX_MARKDOWN + 1)
        for method, path, body, want in (
                ('POST', '/v1/cards', {'markdown': ''}, 400), ('POST', '/v1/cards', {'markdown': 5}, 400),
                ('POST', '/v1/cards', {'markdown': 'x', 'html': '<b>'}, 400), ('POST', '/v1/cards', {'markdown': 'x', 'id': '../etc'}, 400),
                ('POST', '/v1/cards', {'markdown': 'x', 'ttlSec': 0}, 400), ('POST', '/v1/cards', {'markdown': 'x', 'priority': 99}, 400),
                ('POST', '/v1/cards', {'markdown': 'x', 'title': 'a\nb'}, 400), ('POST', '/v1/cards', {'markdown': big}, 413),
                ('POST', '/v1/cards', ['x'], 400), ('POST', '/v1/cards/ci', {'markdown': 'x'}, 405),
                ('PUT', '/v1/cards', {'markdown': 'x'}, 405), ('GET', '/v1/cards/ci', None, 405),
                ('GET', '/v2/cards', None, 404), ('GET', '/cards.json', None, 404), ('DELETE', '/v1/cards/a%2Fb', None, 400)):
            status, reply = self.call(method, path, body)
            self.assertEqual((status, reply['ok']), (want, False), (method, path, body if body != {'markdown': big} else 'big'))
        self.assertEqual(self.call('GET', '/v1/cards')[1]['cards'], [])

    def test_image_is_saved_beside_the_cards_and_removed_with_them(self):
        import base64
        png = b'\x89PNG\r\n\x1a\n' + b'fixture'
        url = lambda kind, data: 'data:image/%s;base64,%s' % (kind, base64.b64encode(data).decode())
        assets = Path(self.temp.name) / 'card-assets'
        self.assertEqual(self.call('POST', '/v1/cards', {'id': 'team', 'markdown': 'x', 'image': url('png', png), 'ttlSec': 60})[0], 200)
        card = self.call('GET', '/v1/cards')[1]['cards'][0]
        self.assertEqual(card['image'], 'card-assets/team.png?v=1000')
        self.assertEqual((assets / 'team.png').read_bytes(), png)
        self.call('PUT', '/v1/cards/team', {'markdown': 'x', 'image': url('gif', b'GIF89a...'), 'ttlSec': 60})
        self.assertEqual(sorted(p.name for p in assets.iterdir()), ['team.gif'])        # replaced, old format gone
        self.call('PUT', '/v1/cards/team', {'markdown': 'no logo now', 'ttlSec': 60})
        self.assertEqual(list(assets.iterdir()), []); self.assertNotIn('image', self.call('GET', '/v1/cards')[1]['cards'][0])
        self.call('PUT', '/v1/cards/team', {'markdown': 'x', 'image': url('png', png), 'ttlSec': 60})
        self.now += 61; self.call('GET', '/v1/cards')
        self.assertEqual(list(assets.iterdir()), [])                                    # expired card takes its image
        for bad, want in ((url('png', b'GIF89a not a png'), 400), ('http://example.invalid/a.png', 400),
                          ('data:image/svg+xml;base64,PHN2Zz4=', 400), ('data:image/png;base64,!!!', 400),
                          (url('png', png + b'x' * PUSH.MAX_IMAGE), 413), (5, 400)):
            status, reply = self.call('POST', '/v1/cards', {'id': 'bad', 'markdown': 'x', 'image': bad})
            self.assertEqual((status, reply['ok']), (want, False))
        self.assertEqual(self.call('GET', '/v1/cards')[1]['cards'], []); self.assertEqual(list(assets.iterdir()), [])

    def test_thumbnails_are_saved_in_the_card_folder_and_removed_with_it(self):
        import base64
        png, webp = b'\x89PNG\r\n\x1a\n' + b't', b'RIFF\x10\x00\x00\x00WEBPVP8 '
        url = lambda kind, data: 'data:image/%s;base64,%s' % (kind, base64.b64encode(data).decode())
        folder = Path(self.temp.name) / 'card-assets' / 'news.thumbs'
        body = {'markdown': '- ![](thumb:0) a\n- ![](thumb:1) b', 'ttlSec': 60, 'thumbs': [url('png', png), url('webp', webp)]}
        self.assertEqual(self.call('PUT', '/v1/cards/news', body)[0], 200)
        card = self.call('GET', '/v1/cards')[1]['cards'][0]
        self.assertEqual(card['thumbs'], ['card-assets/news.thumbs/0.png?v=1000', 'card-assets/news.thumbs/1.webp?v=1000'])
        self.assertEqual(((folder / '0.png').read_bytes(), (folder / '1.webp').read_bytes()), (png, webp))
        self.call('PUT', '/v1/cards/news', dict(body, thumbs=[url('png', png)]))
        self.assertEqual(sorted(p.name for p in folder.iterdir()), ['0.png'])           # replaced, extra picture gone
        self.call('DELETE', '/v1/cards/news')
        self.assertFalse(folder.exists())
        self.call('PUT', '/v1/cards/news', body); self.now += 61; self.call('GET', '/v1/cards')
        self.assertFalse(folder.exists())                                                # expiry takes them too
        for bad, want in (([url('png', b'GIF89a')], 400), ('x', 400), ([url('png', png)] * 17, 400),
                          ([url('png', png + b'x' * PUSH.MAX_THUMB)], 413), (['http://example.invalid/a.png'], 400)):
            status, reply = self.call('PUT', '/v1/cards/bad', {'markdown': 'x', 'thumbs': bad})
            self.assertEqual((status, reply['ok']), (want, False))
        self.assertEqual(self.call('GET', '/v1/cards')[1]['cards'], [])

    def test_oldest_low_priority_card_makes_room(self):
        self.call('POST', '/v1/cards', {'id': 'pinned', 'markdown': 'x', 'priority': 9})
        for n in range(PUSH.MAX_CARDS + 2):
            self.now += 1
            self.assertEqual(self.call('POST', '/v1/cards', {'id': 'c%d' % n, 'markdown': 'x'})[0], 200)
        ids = self.shown()
        self.assertEqual(len(ids), PUSH.MAX_CARDS)
        self.assertEqual(ids[0], 'pinned'); self.assertNotIn('c0', ids); self.assertNotIn('c2', ids); self.assertIn('c3', ids)


if __name__ == '__main__':
    unittest.main()
