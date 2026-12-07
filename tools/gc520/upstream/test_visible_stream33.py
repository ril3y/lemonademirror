# SPDX-License-Identifier: MIT
"""Replay historical saved frame/release records; no display, device or decoder."""
import hashlib
import json
from pathlib import Path
import statistics
import unittest

ROOT = Path(__file__).resolve().parent


class VisibleStream33(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.evidence = json.loads((ROOT / 'evidence.json').read_text())
        cls.scope = cls.evidence['visible_stream33_scope']
        cls.bundle = json.loads((ROOT / cls.scope['bundle_path']).read_text())
        cls.contract = json.loads(cls.bundle['contract_raw_json'])
        cls.stop, cls.good = [json.loads(x['raw_result_json']) for x in cls.bundle['captures']]

    def test_exact_saved_capture_contract_and_fixture_identities(self):
        hashes = ['3e15cf94a5969297da2705a494e43b120e45de259a042d510764b5dd792e9446',
                  '550a1b42610ede8a5c85977b0cf011d10dd2ef065d8c5d19e96d490abb16052e']
        for c, want in zip(self.bundle['captures'], hashes):
            self.assertEqual(hashlib.sha256(c['raw_result_json'].encode()).hexdigest(), want)
            self.assertEqual(c['capture_sha256'], want)
        self.assertEqual(self.bundle['captures'][1]['source_patch_sha256'],
                         '21df29999e9175381a3bacb0625e57504e8f1823829594587ba996ba47e0b4bc')
        self.assertEqual(self.bundle['captures'][1]['client_elf_sha256'],
                         '39e53eb82ed1ed982c9f46c575b2b8f1f0d60648cfe4037fbd8bd395b5c345a2')
        contract_sha = hashlib.sha256(self.bundle['contract_raw_json'].encode()).hexdigest()
        self.assertEqual(contract_sha, 'b23ea2b32ca9a6e65fd61a64f3590542fd6a7645303fb01a09d95a22d93d35fe')
        self.assertEqual(contract_sha, self.scope['contract_sha256'])
        old = json.loads((ROOT / 'fixtures/stream32-contract.json').read_text())
        self.assertEqual(self.good['input_sha256'], old['encoded_sha256'])
        self.assertEqual(self.contract['input_sha256'], self.good['input_sha256'])
        self.assertEqual([x['source_crc32'] for x in self.contract['predictions']],
                         [x['source_crc32'] for x in old['frames']])

    def test_all33_checks_and_presentations_preserve32_image_contract(self):
        r = self.good
        for key, value in {'case':589826, 'state':7, 'error':0, 'cleanup_error':0, 'count':33,
                           'submissions':33, 'source_imports':33, 'source_releases':33,
                           'commits':33, 'presented':33, 'producer_pushed':33,
                           'producer_pulled':33, 'producer_released':33}.items():
            self.assertEqual(r[key], value)
        self.assertEqual(len(r['frames']), 33)
        for i, f in enumerate(r['frames']):
            expected = self.contract['predictions'][i % 32]
            for key, value in {'index':i, 'generation':i+1, 'slot':i%2,
                               'pts_ns':i*1000000000//60, 'stage':9, 'fence_status':1,
                               'presented':1, 'discarded':0, 'kind':15,
                               'mismatches':0, 'guards':0, **expected}.items():
                self.assertEqual(f[key], value)
            self.assertIs(f['pixel_match'], True)
            self.assertIs(f['source_unchanged'], True)
        self.assertIs(self.scope['frame32_repeats_fixture0'], True)
        self.assertEqual(self.scope['distinct_fixture_images'], 32)

    def test_two_slot_release_driven_reuse_and_private_cleanup(self):
        r = self.good
        self.assertEqual((r['render_opens'], r['render_close_calls']), (1, 1))
        storage = {(s['target_device'], s['target_inode']) for s in r['slots']}
        self.assertEqual(len(storage), 2)
        for i, s in enumerate(r['slots']):
            n = 17 if i == 0 else 16
            for key in ('commits', 'releases', 'read_start', 'read_end'):
                self.assertEqual(s[key], n)
            for key in ('allocations', 'mappings', 'exports'):
                self.assertEqual(s[key], 1)
            self.assertEqual(s['features'], self.evidence['hardware_profile']['features'])
        sources = {(f['source_device'], f['source_inode']) for f in r['frames']}
        self.assertEqual(len(sources), 11)
        self.assertFalse(storage & sources)
        for i, f in enumerate(r['frames']):
            self.assertLessEqual(f['fence_ns'], f['source_retired_ns'])
            self.assertLessEqual(f['source_retired_ns'], f['commit_ns'])
            if i >= 2:
                self.assertLessEqual(r['frames'][i-2]['release_receive_ns'], f['submit_ns'])
        for key in ('roles_destroyed', 'role_removed_acknowledged', 'restored_sync',
                    'buffer_objects_destroyed', 'private_cleanup_called', 'producer_eos'):
            self.assertIs(r[key], True)
        self.assertEqual((r['producer_read_start'], r['producer_read_end'], r['producer_readbacks']), (66,66,66))

    def test_recompute_host_latency_and_deliberately_slow_presentation_rate(self):
        frames = self.good['frames']
        latency = [f['fence_ns']-f['submit_ns'] for f in frames]
        metric = self.scope['host_submit_to_known_fence_ns']
        self.assertEqual((len(latency), statistics.mean(latency), max(latency)),
                         (metric['samples'], metric['mean'], metric['max']))
        self.assertAlmostEqual(statistics.mean(latency)/1e6, 6.702853757575758)
        self.assertAlmostEqual(max(latency)/1e6, 9.019114)
        span = frames[-1]['presentation_ns']-frames[0]['presentation_ns']
        measure = self.scope['diagnostic_presentation_intervals']
        self.assertEqual(span, measure['span_ns'])
        self.assertEqual(32e9/span, measure['rate_per_second'])
        self.assertLess(measure['rate_per_second'], 3)
        self.assertIs(measure['cadence_qualification'], False)
        self.assertIs(self.good['panel60_qualified'], False)

    def test_software_success_keeps_external_clean_kernel_gate_failed(self):
        scope = self.scope
        self.assertIs(scope['software_correctness_pass'], True)
        self.assertIs(scope['frozen_clean_kernel_gate_pass'], False)
        self.assertIs(scope['overall_frozen_manifest_pass'], False)
        memory = self.good['memory_context']
        self.assertEqual({x['CmaTotal_kB'] for x in memory}, {131072})
        self.assertEqual(min(x['CmaFree_kB'] for x in memory), 9664)
        self.assertIs(scope['memory_context']['continuous_minimum_measured'], False)
        k = scope['external_kernel_context']
        self.assertEqual((k['cma_failure_count_reported'], k['pages_requested'], k['request_bytes']), (1,893,3657728))
        self.assertEqual(k['journal_successful_buffer_creations'], {'bitstream':2, 'capture':11})
        for key in ('blanket_zero_kernel_warnings', 'kernel_caller_stack_available',
                    'specific_fallback_path_runtime_proven'):
            self.assertIs(k[key], False)

    def test_preceding_watchdog_stop_is_not_retroactively_completed(self):
        r = self.stop
        self.assertEqual(self.bundle['captures'][0]['software_verdict'], 'STOP')
        self.assertEqual((r['state'], r['error'], r['submissions'], r['presented']), (8,-125,19,19))
        self.assertEqual((r['source_imports'], r['source_releases']), (20,20))
        self.assertIs(r['producer_eos'], False)
        complete = [f for f in r['frames'] if f['stage'] == 9]
        self.assertEqual(len(complete), 19)
        self.assertTrue(all(f['pixel_match'] and f['source_unchanged'] and f['kind'] == 15 for f in complete))
        self.assertTrue(all(f['mismatches'] == f['guards'] == 0 for f in complete))

    def test_scoped_evidence_cannot_promote_image_or_renderer(self):
        self.assertIs(self.evidence['thirty_three_frame_two_target_wayland_correctness_observed'], True)
        for key in ('sustained_cadence_qualified_by_this_run', 'overlays_qualified_by_this_run',
                    'generic_renderer_qualified_by_this_run', 'default_image_changed',
                    'raw_actual_GPU_target_snapshots_available'):
            self.assertIs(self.scope[key], False)
        self.assertIn('c8b13a8', self.scope['later_serial_cadence_evidence_recorded_separately'])


if __name__ == '__main__':
    unittest.main()
