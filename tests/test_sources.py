"""Data sources: each source against a fake context (no network), and the runner's card logic."""
import datetime
import importlib.machinery
import importlib.util
import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / 'ui/lumenos-ui'))
import sources  # noqa: E402
loader = importlib.machinery.SourceFileLoader('sources_runner', str(REPO / 'ui/lumenos-ui/lumenos-sources.py'))
spec = importlib.util.spec_from_loader('sources_runner', loader)
RUNNER = importlib.util.module_from_spec(spec); loader.exec_module(RUNNER)

NOW = datetime.datetime(2026, 12, 9, 15, 0).timestamp()


class FakeContext(sources.Context):
    def __init__(self, replies):
        super().__init__()
        self.replies, self.asked = replies, []

    def now(self):
        return NOW

    def get(self, url, max_bytes=None):
        self.asked.append(url)
        reply = next((body for part, body in self.replies.items() if part in url), None)
        if reply is None:
            raise OSError('no route to ' + url)
        return reply if isinstance(reply, bytes) else reply.encode()


def row(label):
    return '<tr><td><a aria-label="%s" class="x" href="/g">t</a></td></tr>' % label


class Sources(unittest.TestCase):
    def test_interface_rejects_bad_config_before_any_fetch(self):
        for bad in ({'kind': 'nope'}, {'kind': 'rss'}, {'kind': 'rss', 'url': 'http://example.invalid/f'},
                    {'kind': 'rss', 'url': 'https://example.invalid/f', 'colour': 'red'},
                    {'kind': 'rss', 'url': 'https://example.invalid/f', 'every': 5},
                    {'kind': 'stocks', 'symbols': ['A B']}, {'kind': 'text', 'markdown': ' '},
                    {'kind': 'maxpreps-schedule', 'teams': [{'label': 'x', 'path': '../etc'}]}, 'rss'):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                sources.create(bad)
        with self.assertRaises(ValueError):
            sources.Context().get('http://example.invalid/plain')
        self.assertEqual(sources.inline(' a|b  *c*\n[d] '), 'a\\|b \\*c\\* \\[d\\]')

    def test_schedule_lists_every_table_row_in_range_and_marks_home_games(self):
        page = ''.join(row(label) for label in (
            '12/8 6:30pm vs Past Game', '12/11 7:30pm at Oasis', '12/18 7:00pm vs Venice', '12/19 TBA vs Golden Gate',
            '12/19 3:30pm vs A &amp; M Prep', '1/7 7:00pm vs Next Year', '12/11 7:30pm at Oasis'))
        girls = row('12/10 7:00pm at Babcock') + row('12/9 TBA vs Today Unknown')
        ctx = FakeContext({'/basketball/schedule/': page, '/girls/schedule/': girls})
        source = sources.create({'kind': 'maxpreps-schedule', 'days': 11, 'home_style': 'pulse #f47b20 #2ec4b6', 'teams': [
            {'label': 'Boys Basketball', 'path': 'fl/town/school/basketball'},
            {'label': 'Girls Basketball', 'path': 'fl/town/school/basketball/girls'},
            {'label': 'Boys Soccer', 'path': 'fl/town/school/soccer'}]})          # this page fails: the rest still show
        lines = source.fetch(ctx).markdown.split('\n')[2:]
        self.assertEqual(lines, [
            '| Wed 9 | TBA | Girls Basketball | [vs Today Unknown]{pulse #f47b20 #2ec4b6} |',
            '| Thu 10 | 7:00 | Girls Basketball | @ Babcock |',
            '| Fri 11 | 7:30 | Boys Basketball | @ Oasis |',
            '| Fri 18 | 7:00 | Boys Basketball | [vs Venice]{pulse #f47b20 #2ec4b6} |',
            '| Sat 19 | 3:30 | Boys Basketball | [vs A & M Prep]{pulse #f47b20 #2ec4b6} |',
            '| Sat 19 | TBA | Boys Basketball | [vs Golden Gate]{pulse #f47b20 #2ec4b6} |'])
        self.assertEqual(ctx.asked[0], 'https://www.maxpreps.com/fl/town/school/basketball/schedule/')
        with self.assertRaises(ValueError):
            source.fetch(FakeContext({}))                                          # every page down: keep the old section

    def test_schedule_falls_back_to_embedded_event_list(self):
        team = 'https://www.maxpreps.com/fl/town/school/basketball/'
        event = lambda start, home, away: {'@type': 'SportsEvent', 'startDate': start,
                                           'homeTeam': {'name': home[0], 'url': home[1]}, 'awayTeam': {'name': away[0], 'url': away[1]}}
        us, them = ('Our High School', team), ('Rival High School', 'https://www.maxpreps.com/fl/x/rival/basketball/')
        page = '<script type="application/ld+json">%s</script>' % json.dumps({'mainEntity': {'url': team, 'event': [
            event('2026-12-12T00:30:00+00:00', them, us), event('2026-12-16T00:00:00+00:00', us, them), {'startDate': 'bad'}]}})
        source = sources.create({'kind': 'maxpreps-schedule', 'teams': [{'label': 'Hoops', 'path': 'fl/town/school/basketball'}]})
        body = source.fetch(FakeContext({'/schedule/': page})).markdown
        self.assertIn('| Hoops | @ Rival |', body); self.assertIn('| Hoops | vs Rival |', body)
        with self.assertRaises(ValueError):
            source.fetch(FakeContext({'/schedule/': '<html>nothing</html>'}))

    def test_rss_takes_titles_as_plain_text_and_refuses_doctype(self):
        feed = ('<rss><channel><title>Feed name</title><item><title>First | *story*</title></item>'
                '<item><title> Second &amp; third </title></item><item><title></title></item><item><title>Fourth</title></item></channel></rss>')
        atom = '<feed xmlns="http://www.w3.org/2005/Atom"><title>F</title><entry><title>Atom one</title></entry></feed>'
        source = sources.create({'kind': 'rss', 'url': 'https://example.invalid/feed', 'count': 2, 'heading': 'Headlines'})
        section = source.fetch(FakeContext({'example.invalid': feed}))
        self.assertEqual((section.heading, section.markdown), ('Headlines', '- First \\| \\*story\\*\n- Second & third'))
        self.assertEqual(source.fetch(FakeContext({'example.invalid': atom})).markdown, '- Atom one')
        for bad in ('<!DOCTYPE x [<!ENTITY a "b">]><rss/>', '<rss><channel/></rss>', 'not xml'):
            with self.subTest(bad=bad), self.assertRaises(Exception):
                source.fetch(FakeContext({'example.invalid': bad}))

    def test_rss_thumbnails_are_fetched_small_checked_and_optional(self):
        png, webp = b'\x89PNG\r\n\x1a\n' + b'p' * 2000, b'RIFF\x10\x00\x00\x00WEBPVP8 ' + b'w' * 2000
        npr = ('https://npr.brightspotcdn.com/dims3/default/strip/false/crop/6000x4000+0+0/resize/6000x4000!/'
               'quality/85/format/webp/?url=https%3A%2F%2Fexample.invalid%2Fa.jpg')
        feed = ('<rss xmlns:media="http://search.yahoo.com/mrss/" xmlns:content="http://purl.org/rss/1.0/modules/content/">'
                '<channel>'
                '<item><title>Media thumb</title><media:thumbnail url="https://img.invalid/m.png"/></item>'
                '<item><title>Img in HTML</title><content:encoded>&lt;img src=\'%s\' alt=x&gt;&lt;p&gt;t&lt;/p&gt;</content:encoded></item>'
                '<item><title>Plain http</title><enclosure url="http://img.invalid/h.png" type="image/png"/></item>'
                '<item><title>Not an image</title><media:content url="https://img.invalid/fake.png" medium="image"/></item>'
                '<item><title>Unreachable</title><media:thumbnail url="https://down.invalid/x.png"/></item>'
                '<item><title>No picture</title></item>'
                '<item><title>Tracker first</title><content:encoded>&lt;img src="https://img.invalid/include/tracking/rss-pixel.png?s=1"&gt;'
                '&lt;img src="https://img.invalid/m.png"&gt;</content:encoded></item>'
                '<item><title>Tiny</title><media:thumbnail url="https://img.invalid/tiny.png"/></item>'
                '</channel></rss>') % npr.replace('&', '&amp;amp;')
        ctx = FakeContext({'example.invalid/feed': feed, 'img.invalid/m.png': png, 'resize/320x214/': webp,
                           'img.invalid/fake.png': b'<svg/>', 'img.invalid/h.png': png,
                           'img.invalid/tiny.png': png[:200]})
        section = sources.create({'kind': 'rss', 'url': 'https://example.invalid/feed', 'count': 8,
                                  'thumbnails': True}).fetch(ctx)
        self.assertEqual(section.markdown.splitlines(), [
            '- ![](thumb:0) Media thumb', '- ![](thumb:1) Img in HTML', '- Plain http',
            '- Not an image', '- Unreachable', '- No picture', '- ![](thumb:2) Tracker first', '- Tiny'])
        self.assertEqual(section.thumbs, (('png', png), ('webp', webp), ('png', png)))
        self.assertFalse(any('resize/6000x4000' in url or url.startswith('http:') or 'tracking' in url for url in ctx.asked))
        plain = FakeContext({'example.invalid/feed': feed})
        self.assertNotIn('![](', sources.create({'kind': 'rss', 'url': 'https://example.invalid/feed'}).fetch(plain).markdown)
        self.assertEqual(plain.asked, ['https://example.invalid/feed'])          # off by default: no picture fetches
        with self.assertRaises(ValueError):
            sources.create({'kind': 'rss', 'url': 'https://example.invalid/feed', 'thumbnails': 'yes'})

    def test_card_numbers_pictures_across_sections_and_keeps_the_budget(self):
        png = b'\x89PNG\r\n\x1a\n' + b'p' * 100
        one = sources.Section('- ![](thumb:0) a\n- ![](thumb:1) b', 'One', (('png', png), ('png', png)))
        two = sources.Section('- ![](thumb:0) c\n- ![](thumb:7) gone', 'Two', (('png', png),))
        markdown, thumbs = sources.compose_card([one, two])
        self.assertEqual(markdown, '## One\n\n- ![](thumb:0) a\n- ![](thumb:1) b\n\n## Two\n\n- ![](thumb:2) c\n-  gone')
        self.assertEqual(len(thumbs), 3)
        markdown, thumbs = sources.compose_card([one, two], budget=2 * len(png))
        self.assertIn('- ![](thumb:1) b', markdown); self.assertIn('-  c', markdown); self.assertEqual(len(thumbs), 2)
        lying = sources.Section('![](thumb:0) x', '', (('png', b'GIF89a'),))
        self.assertEqual(sources.compose_card([lying]), (' x', []))
        card = RUNNER.Card({'id': 'n', 'sources': [{'kind': 'text', 'markdown': 'x'}]})
        card.sections = [(one, NOW)]
        self.assertEqual(card.payload()['thumbs'][0][:22], 'data:image/png;base64,')

    def test_stocks_show_price_and_signed_coloured_change(self):
        quote = lambda name, price, previous: json.dumps({'chart': {'result': [{'meta': {
            'shortName': name, 'regularMarketPrice': price, 'chartPreviousClose': previous}}]}})
        ctx = FakeContext({'%5EGSPC': quote('S&P 500', 7178.69, 7257.08), 'ACME': quote('Acme | Co', 12.5, 10)})
        rows = sources.create({'kind': 'stocks', 'symbols': ['^GSPC', 'ACME']}).fetch(ctx).markdown.split('\n')[2:]
        self.assertEqual(rows, ['| S&P 500 | 7,178.69 | [-1.08%]{#ff6b6b} |', '| Acme \\| Co | 12.50 | [+25.00%]{#3ddc84} |'])
        with self.assertRaises(Exception):
            sources.create({'kind': 'stocks', 'symbols': ['ACME']}).fetch(FakeContext({'ACME': quote('A', None, 10)}))

    def test_card_stacks_sections_keeps_last_good_and_drops_stale(self):
        feed = '<rss><channel><item><title>News</title></item></channel></rss>'
        card = RUNNER.Card({'id': 'brief', 'title': 'Brief', 'priority': 2, 'sources': [
            {'kind': 'text', 'heading': 'Note', 'markdown': 'hello'},
            {'kind': 'rss', 'heading': 'Headlines', 'url': 'https://example.invalid/feed', 'every': 60}]})
        logged = []
        self.assertTrue(card.refresh(FakeContext({'example.invalid': feed}), 1000, logged.append))
        body = card.payload()
        self.assertEqual(body['markdown'], '## Note\n\nhello\n\n## Headlines\n\n- News')
        self.assertEqual((body['title'], body['priority'], body['ttlSec']), ('Brief', 2, 3 * 3600))
        self.assertFalse(card.refresh(FakeContext({}), 1030, logged.append))                # nothing due yet
        self.assertFalse(card.refresh(FakeContext({}), 1061, logged.append))                # feed down: last good kept
        self.assertEqual(len(logged), 1); self.assertIn('rss failed', logged[0])
        self.assertIn('- News', card.payload()['markdown'])
        self.assertTrue(card.refresh(FakeContext({}), 1000 + 181, logged.append))           # three periods old: dropped
        self.assertEqual(card.payload()['markdown'], 'hello')                               # one section: no heading

    def test_config_is_validated_whole_and_logo_file_is_optional(self):
        temp = tempfile.TemporaryDirectory(); self.addCleanup(temp.cleanup)
        path = Path(temp.name) / 'sources.json'
        good = {'id': 'a', 'sources': [{'kind': 'text', 'markdown': 'x'}]}
        for bad in ({'cards': [good, good]}, {'cards': [dict(good, id='a/b')]}, {'cards': [dict(good, sources=[])]},
                    {'cards': [dict(good, image='logo.svg')]}, {'cards': [dict(good, colour='x')]}, {'cards': 'x'}, []):
            path.write_text(json.dumps(bad))
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                RUNNER.load_cards(str(path))
        logo = Path(temp.name) / 'logo.png'; logo.write_bytes(b'\x89PNG\r\n\x1a\nfixture')
        path.write_text(json.dumps({'cards': [dict(good, image=str(logo)), dict(good, id='b', image=str(logo) + '.missing.png')]}))
        with_logo, without = RUNNER.load_cards(str(path))
        for card in (with_logo, without):
            card.refresh(FakeContext({}), 1000, lambda message: None)
        self.assertTrue(with_logo.payload()['image'].startswith('data:image/png;base64,iVBORw0KGg'))
        self.assertNotIn('image', without.payload())


if __name__ == '__main__':
    unittest.main()
