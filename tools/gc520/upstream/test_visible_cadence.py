# SPDX-License-Identifier: MIT
"""Replay saved per-surface cadence; no hardware, display or decoder execution."""
import collections
import copy
import hashlib
import json
from pathlib import Path
import statistics
import unittest

ROOT = Path(__file__).resolve().parent


def cadence_criterion(record):
    """The saved window's strict timestamp/sequence criterion, not a runtime gate."""
    if len(record['frames']) != 333 or record['measured_first'] != 32 or record['measured_count'] != 300:
        return False
    measured = record['frames'][32:332]
    if any(f['presented'] != 1 or f['discarded'] or f['kind'] != 15 for f in record['frames']):
        return False
    for a, b in zip(measured, measured[1:]):
        dt = b['presentation_ns'] - a['presentation_ns']
        if b['sequence'] - a['sequence'] != 1 or not 9 * 10**9 <= dt * 600 <= 11 * 10**9:
            return False
    span = measured[-1]['presentation_ns'] - measured[0]['presentation_ns']
    return 99 * 299 * 10**9 <= 100 * 60 * span <= 101 * 299 * 10**9


class VisibleCadence(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.evidence = json.loads((ROOT / 'evidence.json').read_text())
        cls.scope = cls.evidence['visible_cadence_scope']
        cls.bundle = json.loads((ROOT / cls.scope['bundle_path']).read_text())
        prior = json.loads((ROOT / cls.bundle['contract_bundle']).read_text())
        cls.contract = json.loads(prior['contract_raw_json'])
        cls.results = [json.loads(c['raw_result_json']) for c in cls.bundle['captures']]

    def test_exact_raw_records_same_artifacts_and_external_camera_context(self):
        identities = ['922ac401dbd272725f8a82be552acb887dbca10da7f086a31d48cfc0f5ddbff0',
                      'e2e5d32939f0bc87af0d0dbf2cffa90023144cbf075ada8bc6a1b2be32005241']
        for c, expected, active in zip(self.bundle['captures'], identities, [True,False]):
            self.assertEqual(hashlib.sha256(c['raw_result_json'].encode()).hexdigest(), expected)
            self.assertEqual(c['capture_sha256'], expected)
            self.assertEqual(c['source_patch_sha256'], '26b1058c3faca33bfdf3b0905a908dfd06375a109572bdfcb525e569719d0bc1')
            self.assertEqual(c['client_elf_sha256'], '046cf2f8328c425144b584bac4a626c5313d09f16c39db545af5588c8462ed81')
            self.assertIs(c['external_camera_reader_active_reported'], active)
        self.assertEqual(self.results[1]['input_sha256'], self.contract['input_sha256'])

    def test_every_frame_known_fence_profile_and_release_before_slot_reuse(self):
        for r in self.results:
            for k in ('submissions','commits','presented','source_imports','source_releases',
                      'producer_pushed','producer_pulled','producer_released'):
                self.assertEqual(r[k], 333)
            self.assertEqual((r['render_opens'],r['render_close_calls']), (1,1))
            self.assertEqual(len(r['frames']), 333)
            source = {(f['source_device'],f['source_inode']) for f in r['frames']}
            target = {(s['target_device'],s['target_inode']) for s in r['slots']}
            self.assertEqual((len(source),len(target)), (11,2))
            self.assertFalse(source & target)
            for i,f in enumerate(r['frames']):
                for key,value in {'index':i,'generation':i+1,'pts_ns':i*10**9//60,'slot':i%2,
                                  'stage':9,'fence_status':1,'kind':15,'presented':1,'discarded':0}.items():
                    self.assertEqual(f[key],value)
                self.assertLessEqual(f['fence_ns'],f['source_retired_ns'])
                self.assertLessEqual(f['source_retired_ns'],f['commit_ns'])
                if i>=2:
                    release=r['frames'][i-2]['release_receive_ns']
                    self.assertEqual(f['reused_release_receive_ns'],release)
                    self.assertLessEqual(release,f['submit_ns'])
            for i,s in enumerate(r['slots']):
                self.assertEqual((s['commits'],s['releases']), (167-i,167-i))
                self.assertEqual(s['features'],self.evidence['hardware_profile']['features'])
            for k in ('producer_eos','roles_destroyed','role_removed_acknowledged',
                      'restored_sync','buffer_objects_destroyed','private_cleanup_called'):
                self.assertIs(r[k],True)

    def test_only_outer_diagnostic_endpoints_have_pixel_evidence(self):
        for r in self.results:
            for i,f in enumerate(r['frames']):
                checked=i in (0,332)
                for k in ('diagnostic','pixel_match','source_unchanged'):
                    self.assertIs(f[k],checked)
                for k in ('source_crc32','target_crc32'):
                    self.assertEqual(f[k],self.contract['predictions'][i%32][k] if checked else 0)
                for k in ('owner_read_begin_ns','owner_read_end_ns','compare_end_ns','source_snapshot_end_ns'):
                    self.assertEqual(f[k]>0,checked)
            self.assertEqual((r['producer_read_start'],r['producer_read_end'],r['producer_readbacks']), (4,4,4))
        self.assertIs(self.scope['measured_frame_pixels_checked'],False)

    def test_saved_strict_cadence_keeps_first_stop_and_second_pass(self):
        self.assertFalse(cadence_criterion(self.results[0]))
        self.assertTrue(cadence_criterion(self.results[1]))
        for c,r,expected in zip(self.bundle['captures'],self.results,[{'1':295,'2':4},{'1':299}]):
            m=r['frames'][32:332]
            counts=collections.Counter(str(b['sequence']-a['sequence']) for a,b in zip(m,m[1:]))
            self.assertEqual(dict(counts),expected)
            gaps=[b['presentation_ns']-a['presentation_ns'] for a,b in zip(m,m[1:])]
            self.assertEqual(len(gaps),299)
            metric=c['metrics']['interval_ns']
            self.assertEqual((sum(gaps),statistics.mean(gaps),min(gaps),max(gaps)),
                             (metric['sum'],metric['mean'],metric['min'],metric['max']))
            self.assertEqual(299e9/sum(gaps),c['metrics']['presented_rate_hz'])
        self.assertEqual(self.bundle['captures'][0]['saved_cadence_criterion'],'STOP')
        self.assertEqual(self.bundle['captures'][1]['saved_cadence_criterion'],'PASS')

    def test_host_latency_and_advisory_margin_are_separate_from_presentations(self):
        for c,r in zip(self.bundle['captures'],self.results):
            m=r['frames'][32:332];latency=[f['fence_ns']-f['submit_ns'] for f in m]
            metric=c['metrics']['host_submit_to_known_fence_ns']
            self.assertEqual((statistics.mean(latency),max(latency)),(metric['mean'],metric['max']))
            for previous,current in zip(r['frames'],r['frames'][1:]):
                deadline=previous['presentation_ns']+previous['refresh_ns']-7000000
                self.assertEqual(current['advisory_deadline_ns'],deadline)
                self.assertEqual(current['enqueue_margin_ns'],deadline-current['commit_ns'])
                self.assertEqual(current['flush_margin_ns'],deadline-current['flush_ns'])
            negative=sum(f['enqueue_margin_ns']<0 for f in m)
            self.assertEqual(negative,c['metrics']['negative_advisory_enqueue_margins'])
            self.assertIs(r['advisory_deadline_is_server_processing_proof'],False)
        self.assertEqual([c['metrics']['negative_advisory_enqueue_margins'] for c in self.bundle['captures']],[3,0])
        self.assertIs(self.scope['controlled_causal_CPU_or_GPU_timing_proof'],False)

    def test_process_success_and_zero_copy_do_not_clear_external_cma_failure(self):
        for c,r in zip(self.bundle['captures'],self.results):
            self.assertEqual((r['state'],r['error'],r['cleanup_error'],c['process_exit']),(7,0,0,0))
            self.assertIs(r['panel60_qualified'],False)
            self.assertEqual(c['frozen_clean_kernel_gate'],'STOP')
            self.assertIs(c['overall_frozen_manifest_pass'],False)
            self.assertIs(c['external_kernel_context']['cma_warning_reported'],True)
            self.assertEqual(c['external_kernel_context']['request_bytes'],893*4096)
            self.assertEqual({m['CmaTotal_kB'] for m in r['memory_context']},{131072})
            self.assertEqual(min(m['CmaFree_kB'] for m in r['memory_context']),9664)

    def test_timing_mutations_refuse_even_when_average_or_process_state_looks_good(self):
        good=self.results[1]
        bad=copy.deepcopy(good);bad['frames'][150]['sequence']+=1
        self.assertFalse(cadence_criterion(bad))
        bad=copy.deepcopy(good);bad['frames'][150]['presentation_ns']+=4000000
        self.assertFalse(cadence_criterion(bad))
        bad=copy.deepcopy(good);origin=bad['frames'][32]['presentation_ns']
        for f in bad['frames'][32:332]:f['presentation_ns']=origin+(f['presentation_ns']-origin)*1015//1000
        self.assertFalse(cadence_criterion(bad))
        bad=copy.deepcopy(good);bad['frames'][150]['kind']=7
        self.assertFalse(cadence_criterion(bad))

    def test_scoped_window_does_not_promote_kiosk_image_or_concurrent_cv(self):
        self.assertIs(self.evidence['three_hundred_measured_presentations_consecutive_vblank_window_observed'],True)
        for k in ('resident_kiosk_FPS_counter_implemented','overlays_or_UI_qualified',
                  'concurrent_camera_CV_qualified','sustained_or_soak_qualified','generic_renderer_qualified',
                  'default_image_changed','source_image_cma256_hardware_qualified_by_these_runs',
                  'panel60_qualified','overall_frozen_manifest_pass','raw_actual_GPU_target_snapshots_available'):
            self.assertIs(self.scope[k],False)


if __name__=='__main__':
    unittest.main()
