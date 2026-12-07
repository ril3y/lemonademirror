#!/usr/bin/env python3
"""Pure tests for the on-glass debug probe; no camera, ffmpeg, backlight or service."""
import importlib.machinery
import importlib.util
import json
import os
from pathlib import Path
import tempfile
import unittest
import unittest.mock

REPO = Path(__file__).resolve().parents[1]


def load(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(REPO / path))
    spec = importlib.util.spec_from_loader(name, loader)
    module = importlib.util.module_from_spec(spec); loader.exec_module(module)
    return module


PROBE = load('debug_probe', 'services/lumenos-debug/lumenos-debug-probe.py')
POLICY = load('dim_policy', 'services/lumenos-dim/lumenos-dim.py')


class DebugProbeTest(unittest.TestCase):
    def test_rotation_swaps_published_size_and_rejects_odd_angles(self):
        self.assertEqual(PROBE.output_size(160, 90, 270), (90, 160))
        self.assertEqual(PROBE.output_size(160, 90, 180), (160, 90))
        with self.assertRaises(ValueError): PROBE.output_size(160, 90, 45)
        command = PROBE.ffmpeg_command('/dev/video10', 160, 90, 270, True)
        self.assertIn('scale=160:90:flags=fast_bilinear,transpose=2,hflip', command)
        self.assertFalse(any('fps=' in part for part in command))   # source rate must stay measurable
        self.assertNotIn('/dev/video0', command)

    def test_only_shared_loopback_is_accepted(self):
        with self.assertRaises(SystemExit): PROBE.parse_args(['--device', '/dev/video0'])

    def test_uniform_exposure_step_is_not_motion_but_local_change_is(self):
        w, h, gx, gy = 20, 20, 4, 4
        still = PROBE.cell_means(bytes([100]) * (w * h), w, h, gx, gy)
        brighter = PROBE.cell_means(bytes([130]) * (w * h), w, h, gx, gy)
        step = PROBE.motion_scores(brighter, still, 10)
        self.assertEqual(step['changed_pct'], 0.0)      # median subtraction cancels it
        self.assertEqual(step['mean_abs'], 30.0)        # the whole-frame mean does not
        frame = bytearray([100]) * (w * h)
        for y in range(5):
            for x in range(5): frame[y * w + x] = 200   # one cell (top-left) changes
        local = PROBE.motion_scores(PROBE.cell_means(bytes(frame), w, h, gx, gy), still, 10)
        self.assertEqual(local['changed_pct'], 6.2)
        self.assertEqual(local['mask'], '1' + '0' * 15)
        self.assertLess(local['mean_abs'], 8)           # why presence-cam misses a wave
        self.assertIsNone(PROBE.motion_scores(still, None, 10)['changed_pct'])
        with self.assertRaises(ValueError): PROBE.cell_means(b'short', w, h, gx, gy)

    def test_policy_snapshot_counts_down_and_never_raises(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / 'presence').write_text('1000.0\n'); (root / 'health').write_text('50.0\n')
            conf = root / 'dim.conf'
            conf.write_text(f'PRESENCE_FILE={root}/presence\nSOURCE_HEARTBEAT_FILE={root}/health\n'
                            f'SETTINGS_FILE={root}/settings.json\nIDLE_TIMEOUT=60\nPREDIM_LEAD=10\n')
            snap = PROBE.policy_snapshot(POLICY, str(conf), 1020.0, 51.0)
            self.assertEqual((snap['mode'], snap['offIn'], snap['predimIn']), ('full', 40.0, 30.0))
            self.assertEqual(PROBE.policy_snapshot(POLICY, str(conf), 1055.0, 51.0)['mode'], 'predim')
            self.assertEqual(PROBE.policy_snapshot(POLICY, str(conf), 1055.0, 99.0)['status'], 'unavailable')
            (root / 'settings.json').write_text('{"idleSleepSec":20}')
            self.assertEqual(PROBE.policy_snapshot(POLICY, str(conf), 1005.0, 51.0)['offIn'], 15.0)
            conf.write_text('IDLE_TIMEOUT=-1\n')
            self.assertFalse(PROBE.policy_snapshot(POLICY, str(conf), 1.0, 1.0)['ok'])

    def test_event_log_reports_transitions_only_and_snapshot_is_atomic_json(self):
        log = PROBE.EventLog(size=3)
        log.changed('mode', 'full', 'first', 1.0); self.assertEqual(len(log.items), 0)
        log.changed('mode', 'full', 'same', 2.0); self.assertEqual(len(log.items), 0)
        log.changed('mode', 'off', 'dim policy -> OFF', 3.0)
        self.assertEqual([e['msg'] for e in log.items], ['dim policy -> OFF'])
        with tempfile.TemporaryDirectory() as tmp:
            out = os.path.join(tmp, 'debug.json')
            PROBE.write_atomic(out, {'api': 1, 'events': list(log.items)})
            self.assertEqual(json.loads(Path(out).read_text())['api'], 1)
            self.assertEqual(os.listdir(tmp), ['debug.json'])

    def test_feeder_score_matches_the_probe_idea_on_its_own_geometry(self):
        cam = load('presence_cam', 'services/lumenos-dim/lumenos-presence-cam.py')
        w, h = 48, 36
        still = cam.cell_means(bytes([90]) * (w * h), w, h, 3)
        self.assertEqual(len(still), 16 * 12)
        self.assertEqual(cam.changed_pct(cam.cell_means(bytes([140]) * (w * h), w, h, 3), still, 10), 0.0)
        frame = bytearray([90]) * (w * h)
        for y in range(12, 24):
            for x in range(18, 30): frame[y * w + x] = 180   # a 12x12 px "hand" = 16 cells
        self.assertAlmostEqual(cam.changed_pct(cam.cell_means(bytes(frame), w, h, 3), still, 10), 100 * 16 / 192)
        with self.assertRaises(ValueError): cam.changed_pct(still, still[:-1], 10)

    def test_swipe_tracker_reads_direction_once_and_ignores_bodies_and_noise(self):
        gx, gy = 18, 32
        def blob(col, row, size=3):
            cells = ['0'] * (gx * gy)
            for y in range(row, row + size):
                for x in range(col, col + size): cells[y * gx + x] = '1'
            return ''.join(cells)
        tracker = PROBE.SwipeTracker(arm=False)
        fired = [tracker.update(0.07 * i, blob(col, 14), gx, gy) for i, col in enumerate((13, 11, 9, 7, 5, 3))]
        hits = [f for f in fired if f]
        self.assertEqual([h['dir'] for h in hits], ['left'])          # one signal, then locked
        self.assertTrue(tracker.locked)
        self.assertIsNone(tracker.update(0.5, blob(12, 14), gx, gy))  # still locked while moving
        tracker.update(0.6, '0' * (gx * gy), gx, gy); tracker.update(1.0, '0' * (gx * gy), gx, gy)
        self.assertFalse(tracker.locked)                              # quiet view releases it
        down = [tracker.update(2 + 0.07 * i, blob(8, row), gx, gy) for i, row in enumerate((4, 9, 14, 19))]
        self.assertEqual([d['dir'] for d in down if d], ['down'])
        # A hand with a forearm hanging below it: the tracked point stays on the hand.
        def arm(col, top=6):
            cells = list(blob(col, top))
            for y in range(top + 3, gy):
                for x in (8, 9): cells[y * gx + x] = '1'              # forearm, fixed column
            cells[1 * gx + 16] = '1'                                  # one stray noisy cell above
            return ''.join(cells)
        raised = PROBE.SwipeTracker(arm=False)
        raised.update(0.0, arm(12), gx, gy)
        self.assertLess(raised.centroid[1], 0.32)                     # near the hand, not mid-arm
        self.assertGreater(raised.centroid[0], 0.6)                   # and not dragged to the arm/noise column
        moves = [raised.update(0.07 * i, arm(col), gx, gy) for i, col in enumerate((12, 10, 8, 6, 4, 2), 1)]
        self.assertEqual([m['dir'] for m in moves if m], ['left'])    # no spurious "down" first
        body = PROBE.SwipeTracker(arm=False)
        self.assertIsNone(body.update(0.0, '1' * (gx * gy), gx, gy)); self.assertIsNone(body.centroid)
        speck = PROBE.SwipeTracker(arm=False)
        self.assertIsNone(speck.update(0.0, blob(2, 2, 1), gx, gy))   # below min_cells
        slow = PROBE.SwipeTracker(arm=False)
        self.assertFalse(any(slow.update(1.0 * i, blob(col, 14), gx, gy) for i, col in enumerate((13, 9, 5, 1))))

    def test_swipe_needs_a_raise_and_hold_before_it_counts(self):
        gx, gy = 18, 32
        quiet = '0' * (gx * gy)
        def blob(col, row):
            cells = ['0'] * (gx * gy)
            for y in range(row, row + 3):
                for x in range(col, col + 3): cells[y * gx + x] = '1'
            return ''.join(cells)
        def sweep(tracker, start, cols=(13, 11, 9, 7, 5, 3)):
            return [f for f in (tracker.update(start + 0.07 * i, blob(c, 10), gx, gy) for i, c in enumerate(cols)) if f]
        tracker = PROBE.SwipeTracker()
        self.assertEqual(sweep(tracker, 0.0), [])                    # un-armed movement never fires
        raise_hand = [tracker.update(1.0 + 0.07 * i, blob(13, row), gx, gy) for i, row in enumerate((24, 19, 14, 10))]
        self.assertFalse(any(raise_hand))                            # raising is not an UP signal
        armed = []
        for i in range(8):
            tracker.update(1.3 + 0.07 * i, quiet, gx, gy); armed.append(tracker.just_armed)
        self.assertEqual(armed.count(True), 1)                       # the hold arms it, once
        self.assertEqual(tracker.armed_at, (0.806, 0.359))   # centre of the 3x3 blob at col 13, row 10
        self.assertEqual([f['dir'] for f in sweep(tracker, 2.0)], ['left'])
        self.assertEqual(sweep(tracker, 2.6, cols=(3, 5, 7, 9, 11, 13)), [])   # locked and disarmed after firing
        # Rules learned from the first on-glass wizard run:
        back = [f for f in (tracker.update(2.6 + 0.07 * i, blob(c, 10), gx, gy) for i, c in enumerate((3, 5, 7))) if f]
        for i in range(8): tracker.update(2.9 + 0.07 * i, quiet, gx, gy)        # pause at the end of the swipe
        self.assertEqual(back + sweep(tracker, 3.6, cols=(3, 5, 7, 9, 11, 13)), [])   # return stroke is not a RIGHT
        lowered = PROBE.SwipeTracker()
        for i, row in enumerate((10, 14, 19, 24)): lowered.update(0.07 * i, blob(13, row), gx, gy)   # hand goes DOWN
        for i in range(8): lowered.update(0.3 + 0.07 * i, quiet, gx, gy)
        self.assertEqual(lowered.armed_until, 0.0)                               # lowering then resting does not arm
        self.assertFalse(any(lowered.update(1.0 + 0.07 * i, blob(13, row), gx, gy) for i, row in enumerate((24, 19, 14, 10))))
        late = PROBE.SwipeTracker()
        late.update(0.0, blob(13, 10), gx, gy)
        for i in range(60): late.update(0.1 + 0.07 * i, quiet, gx, gy)
        self.assertEqual(sweep(late, 6.0), [])                       # the arming window expired
        walker = PROBE.SwipeTracker()
        walker.update(0.0, blob(13, 10), gx, gy); walker.update(0.07, '1' * (gx * gy), gx, gy)
        for i in range(8): walker.update(0.14 + 0.07 * i, quiet, gx, gy)
        self.assertEqual(sweep(walker, 1.0), [])                     # a body moving cancels the hold

    def test_shipped_wizard_files_load_and_bad_ones_are_rejected(self):
        files = sorted((REPO / 'services/lumenos-debug/wizards').glob('*.json'))
        self.assertGreaterEqual(len(files), 3)
        for path in files:
            spec = PROBE.load_wizard(str(path))
            self.assertEqual(spec['id'], path.stem)
            self.assertTrue(all(len(step['say']) <= 60 for step in spec['steps']), path.name)  # must fit the glass
        with tempfile.TemporaryDirectory() as tmp:
            bad = Path(tmp) / 'w.json'
            for text in ('[]', '{"id":"x","steps":[]}', '{"id":"../x","steps":[{"id":"a","say":"hi"}]}',
                         '{"id":"x","steps":[{"id":"a","say":"hi"},{"id":"a","say":"again"}]}',
                         '{"id":"x","steps":[{"id":"a","say":"hi","seconds":9999}]}',
                         '{"id":"x","steps":[{"id":"a","say":"hi","signals":["sideways"]}]}',
                         '{"id":"x","steps":[{"id":"a","say":"hi","checks":[{"metric":"m","stat":"max","op":"~","value":1}]}]}'):
                bad.write_text(text)
                with self.assertRaises(ValueError, msg=text): PROBE.load_wizard(str(bad))
            bad.write_text('{"id":"x","start":{"on":"clap"},"steps":[{"id":"a","say":"hi"}]}')
            with self.assertRaises(ValueError): PROBE.load_wizard(str(bad))
            bad.write_text('{"cancel":true}')
            self.assertEqual(PROBE.load_wizard(str(bad)), {'cancel': True})

    def test_wizard_walks_steps_records_only_during_go_and_judges_them(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'w.json'
            path.write_text(json.dumps({'id': 'demo', 'title': 'Demo', 'steps': [
                {'id': 'still', 'say': 'Stand still', 'ready': 1, 'seconds': 2, 'signals': [],
                 'checks': [{'metric': 'changedPct', 'stat': 'max', 'op': '<=', 'value': 1}]},
                {'id': 'left', 'say': 'Swipe left', 'ready': 1, 'seconds': 2, 'signals': ['left'],
                 'checks': [{'metric': 'armed', 'stat': 'max', 'op': '>=', 'value': 1, 'label': 'armed'}], 'snapshot': 'preview'},
                {'id': 'look', 'say': 'Just look', 'ready': 0, 'seconds': 1, 'snapshot': 'full'}]}))
            spec = PROBE.load_wizard(str(path))
            self.assertEqual(spec['start']['on'], 'raise-hand')       # default: sit and wait for the person
            waiting = PROBE.Wizard(spec, 0.0)
            waiting.update(50.0, {'changedPct': 40.0}, 'left')        # walking over: nothing starts, nothing recorded
            view = waiting.view(50.0)
            self.assertEqual((view['phase'], view['say']), ('waiting', 'Raise your hand and hold it still to begin'))
            waiting.update(60.0, None, None, True)                    # raised and held -> first step's READY
            self.assertEqual((waiting.view(60.5)['phase'], waiting.view(60.5)['say']), ('ready', 'Stand still'))
            self.assertEqual(waiting.results, [])
            ignored = PROBE.Wizard(spec, 0.0); ignored.update(181.0)  # nobody came
            self.assertTrue(ignored.done and ignored.cancelled)
            self.assertEqual(PROBE.Wizard(spec, 0.0, can_wait=False).phase, 'ready')   # no arming gate to wait on
            spec['start']['on'] = 'now'
            wizard = PROBE.Wizard(spec, 100.0)
        view = wizard.view(100.4)
        self.assertEqual((view['phase'], view['say'], view['step'], view['remaining']), ('ready', 'Stand still', 1, 0.6))
        wizard.update(100.5, {'changedPct': 0.3})                     # during READY: counts too (people act early)
        wizard.update(101.0)                                          # READY over -> GO
        self.assertEqual(wizard.view(101.5)['phase'], 'go')
        wizard.update(101.5, {'changedPct': 0.2, 'tipX': None}); wizard.update(102.5, {'changedPct': 0.4})
        wizard.update(103.0)                                          # GO over -> judged
        first = wizard.results[0]
        self.assertTrue(first['ok']); self.assertEqual(first['summary']['changedPct']['max'], 0.4)
        self.assertEqual(len(first['samples']), 3); self.assertEqual(wizard.view(103.1)['last']['ok'], True)
        wizard.update(103.2, {'changedPct': 9.0}, None, True)         # armed in the lead-in: still credited
        wizard.update(104.0)                                          # step 2 GO
        wizard.update(105.1, {'changedPct': 12.0}, 'right', False, b'\x10' * 6, (3, 2))   # wrong way, snapshot at midpoint
        wizard.update(106.0)
        second = wizard.results[1]
        self.assertFalse(second['ok'])
        self.assertEqual([(c['label'], c['ok']) for c in second['checks']], [('signals left', False), ('armed', True)])
        self.assertEqual((second['snapshot']['kind'], second['snapshot']['w']), ('preview', 3))
        wizard.update(106.0); wizard.update(106.6)                    # step 3: ready 0 -> GO, then midpoint
        self.assertEqual(wizard.wants_full_snapshot, 'look')
        wizard.update(107.1)
        self.assertTrue(wizard.done)
        result = wizard.result()
        self.assertEqual((result['passed'], result['failed'], result['completed']), (1, 1, 3))
        self.assertIsNone(result['steps'][2]['ok'])                   # capture-only step has no verdict
        self.assertTrue(wizard.view(108.0)['done'])
        json.dumps(result, allow_nan=False)
        cancelled = PROBE.Wizard({'id': 'c', 'title': 'c', 'steps': [{'id': 'a', 'say': 's', 'ready': 1, 'seconds': 1, 'checks': []}]}, 0.0)
        cancelled.cancel(); self.assertTrue(cancelled.result()['cancelled'])

    def test_palm_score_counts_spread_fingers_and_rejects_fist_and_closed_hand(self):
        def draw(w=110, h=160, fingers=True, gap=4, room=70):
            rows = [bytearray([room]) * w for _ in range(h)]
            def box(x0, y0, x1, y1):
                for y in range(y0, y1):
                    for x in range(x0, x1): rows[y][x] = 200
            box(25, 60, 85, 120)                                     # palm
            box(42, 120, 68, 160)                                    # forearm
            if fingers:
                step = (60 - 3 * gap) // 4
                for i in range(4): box(25 + i * (step + gap), 20, 25 + i * (step + gap) + step, 60)
            return [bytes(r) for r in rows]
        empty = draw(fingers=False); empty = [bytes([70]) * 110 for _ in empty]
        shape = lambda now: PROBE.palm_score(PROBE.clean_mask(PROBE.silhouette(now, empty)))
        open_hand = shape(draw(gap=6))
        self.assertTrue(open_hand['open']); self.assertEqual(open_hand['fingers'], 4)
        fist = shape(draw(fingers=False))
        self.assertFalse(fist['open']); self.assertEqual((fist['fingers'], fist['why']), (1, 'only 1 fingertip'))
        self.assertFalse(shape(draw(gap=0))['open'])                 # fingers together read as one dome
        holes = [bytearray(r) for r in draw(fingers=False)]
        for y in range(70, 110, 6):
            for x in range(30, 80, 9): holes[y][x:x + 3] = bytes([70]) * 3       # shadows inside a fist
        self.assertFalse(shape([bytes(r) for r in holes])['open'])   # only the outline counts
        import random; rng = random.Random(7)
        noisy = [bytes(200 if (v == 70 and rng.random() < 0.03) else v for v in row) for row in draw(gap=0)]
        self.assertFalse(shape(noisy)['open'])                       # camera speckle is not fingers
        brighter = [bytes(min(255, v + 40) for v in row) for row in draw(gap=6)]
        self.assertTrue(shape(brighter)['open'])                     # exposure step cancels
        self.assertEqual(PROBE.count_peaks([None, 9, 2, 9, 3, 9, 9, 1, None], 3), [2, 4, 7])
        self.assertEqual(PROBE.count_peaks([5, 4, 5, 4, 5], 3), [1])  # ripples below the prominence are one bump
        nothing = PROBE.palm_score(PROBE.silhouette(empty, empty))
        self.assertEqual((nothing['open'], nothing['why']), (False, 'nothing new in view'))
        flooded = PROBE.palm_score([bytes([1]) * 50] * 50)
        self.assertEqual(flooded['why'], 'too much changed')
        self.assertEqual(PROBE.row_runs(bytes([0, 1, 1, 0, 1])), [(1, 2), (4, 1)])
        rows, x0, y0, cw, ch = PROBE.crop(bytes(range(100)), 10, 10, 8, -3, 4, 4)
        self.assertEqual((x0, y0, cw, ch, rows[0]), (6, 0, 4, 4, bytes([6, 7, 8, 9])))   # clamped inside the frame

    def test_sharp_stream_is_a_second_output_of_the_same_reader(self):
        command = PROBE.ffmpeg_command('/dev/video10', 160, 90, 270, True, (640, 360, 10, 7))
        chains = [command[i + 1] for i, part in enumerate(command) if part == '-vf']
        self.assertEqual(chains, ['scale=160:90:flags=fast_bilinear,transpose=2,hflip',
                                  'fps=10,scale=640:360:flags=fast_bilinear,transpose=2,hflip'])
        self.assertNotIn('-filter_complex', command)                 # a shared graph made the small stream bursty
        self.assertEqual(command.count('-i'), 1); self.assertEqual(command[-1], 'pipe:7')

    def test_every_detection_is_followed_by_a_rest(self):
        gx, gy = 18, 32
        quiet = '0' * (gx * gy)
        def blob(col, row):
            cells = ['0'] * (gx * gy)
            for y in range(row, row + 3):
                for x in range(col, col + 3): cells[y * gx + x] = '1'
            return ''.join(cells)
        def raise_and_hold(tracker, start):
            for i, row in enumerate((24, 19, 14, 10)): tracker.update(start + 0.07 * i, blob(13, row), gx, gy)
            armed = False
            for i in range(8):
                tracker.update(start + 0.3 + 0.07 * i, quiet, gx, gy); armed = armed or tracker.just_armed
            return armed
        tracker = PROBE.SwipeTracker()
        self.assertTrue(raise_and_hold(tracker, 0.0))                 # armed until ~3.1, then rests 1 s
        self.assertFalse(raise_and_hold(tracker, 3.3))                # inside the rest: no new detection
        self.assertTrue(raise_and_hold(tracker, 4.5))                 # rest over
        tracker.reject(5.0)                                           # "not a palm": window closed, short rest
        self.assertEqual(tracker.armed_until, 0.0)
        self.assertFalse(raise_and_hold(tracker, 5.1))
        self.assertTrue(raise_and_hold(tracker, 6.2))

    def test_cues_are_short_valid_wavs_and_a_missing_player_just_stays_silent(self):
        import wave
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, 'ready.wav')
            PROBE.write_tone(path, PROBE.TONES['ready'], 0.3)
            with wave.open(path) as clip:
                self.assertEqual((clip.getnchannels(), clip.getframerate(), clip.getsampwidth()), (2, 48000, 2))
                self.assertLess(clip.getnframes() / 48000, 0.2)          # a blip, not a tune
                data = clip.readframes(clip.getnframes())
                peak = max(abs(int.from_bytes(data[i:i + 2], 'little', signed=True)) for i in range(0, len(data), 2))
            self.assertTrue(5000 < peak <= 0.3 * 32767 + 1)
        off = PROBE.Sounds(False, 0.3); off.play('ready'); off.close()     # disabled: no files, no process
        self.assertEqual(off.files, {})
        on = PROBE.Sounds(True, 0.3)
        with unittest.mock.patch.object(PROBE.subprocess, 'Popen', side_effect=OSError('no aplay')):
            on.play('ready')
        self.assertEqual(on.files, {}); on.close()

    def test_probe_source_never_writes_presence_or_backlight(self):
        text = (REPO / 'services/lumenos-debug/lumenos-debug-probe.py').read_text()
        writes = [line for line in text.splitlines() if 'open(' in line and ('"w"' in line or "'w'" in line)]
        self.assertEqual(len(writes), 1)                # only write_atomic's fdopen (tones go through wave.open "wb")
        self.assertNotIn('--set-ctrl', text)


class FlickerTest(unittest.TestCase):
    def test_flickering_cells_and_specks_cannot_arm_or_steal_the_tip(self):
        gx, gy = 18, 32
        def frame(*cells):
            out = ['0'] * (gx * gy)
            for x, y in cells: out[y * gx + x] = '1'
            return ''.join(out)
        light = [(1, 0), (2, 0), (3, 0), (2, 1)]                      # a ceiling light: same cells, again and again
        tracker = PROBE.SwipeTracker()
        fired = []
        for i in range(120):                                          # 8 s of an empty room
            tracker.update(i / 15, frame(*light) if i % 3 else frame(), gx, gy)
            fired.append(tracker.just_held or tracker.just_armed)
        self.assertFalse(any(fired[40:]))                             # learned within a few seconds, then silent
        self.assertEqual(tracker.hot, 4)
        hand = [(x, y) for x in (9, 10, 11) for y in (12, 13, 14)]
        tracker.update(8.1, frame(*hand, *light, (16, 3), (5, 25)), gx, gy)
        self.assertEqual(tracker.cells, 9)                            # light and lone specks ignored
        self.assertGreater(tracker.centroid[1], 0.35)                 # the point is on the hand, not the ceiling


class CaptureTest(unittest.TestCase):
    def test_captures_round_trip_prune_and_score_against_labels(self):
        label = load('label_captures', 'scripts/debug/label-captures.py')
        with tempfile.TemporaryDirectory() as tmp:
            store = PROBE.Captures(tmp, limit=2)
            box = [2, 1, 8, 6]
            now, ref = bytes(range(200)), bytes(48)
            for index in range(3):
                ident = store.save("hold", 1000 + index, {"armed": True, "box": box, "verdict": {"open": True, "fingers": 4}},
                                   [("now", 20, 10, now), ("ref", 8, 6, ref), ("clip0", 4, 3, bytes(12))])
                self.assertTrue(ident.endswith(f"-{index + 1:04d}-hold"))
            store.close()
            ids = label.capture_ids(tmp)
            self.assertEqual(len(ids), 2)                                   # oldest pruned, .bin with it
            self.assertEqual(len(os.listdir(tmp)), 4)
            meta, blobs = label.read_capture(tmp, ids[-1])
            self.assertEqual(blobs["now"], (20, 10, now))
            self.assertEqual(blobs["clip0"][2], bytes(12))
            self.assertEqual(label.summary(meta), "armed · OPEN PALM")
            mask = label.silhouette_of(PROBE, meta, blobs)
            self.assertEqual((len(mask), len(mask[0])), (6, 8))
            label.write_labels(tmp, {ids[-1]: {"label": "none", "note": ""}})
            self.assertEqual(label.capture_ids(tmp), ids)                   # labels.json is not a capture
            self.assertEqual(label.read_labels(tmp)[ids[-1]]["label"], "none")
            label.report(tmp)


if __name__ == '__main__':
    unittest.main()
