# SPDX-License-Identifier: MIT
"""Replay two saved Wayland outcomes; never connect to a display or device."""
import hashlib
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parent


class NativeVisibleResult(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())
        cls.scope = cls.evidence["visible_one_frame_scope"]
        cls.bundle = json.loads((ROOT / cls.scope["bundle_path"]).read_text())
        cls.results = [json.loads(c["raw_result_json"]) for c in cls.bundle["captures"]]

    def test_exact_captures_and_single_presented_retired_frame(self):
        self.assertEqual(len(self.results), 2)
        for entry, record in zip(self.bundle["captures"], self.evidence["visible_frame_captures"]):
            self.assertEqual(hashlib.sha256(entry["raw_result_json"].encode()).hexdigest(), record["capture_sha256"])
            self.assertEqual(entry["software_verdict"], record["software_verdict"])
        r = self.results[1]
        for key, value in {"case": 589825, "state": 7, "error": 0, "cleanup_error": 0,
                           "render_error": 0, "render_cleanup_error": 0, "submit_attempts": 1,
                           "fence_status": 1, "source_imports": 1, "target_imports": 1,
                           "packet_words": 1774, "bands": 120, "bytes_compared": 11412992,
                           "presented": 1, "discarded": 0, "buffer_releases": 1,
                           "target_mismatches": 0, "target_guard_mismatches": 0,
                           "source_crc32": 2022052628, "target_crc32": 1755748580}.items():
            self.assertEqual(r[key], value)
        for key in ("fence_checked", "pixel_match", "source_unchanged", "buffer_accepted",
                    "hold_complete", "producer_released", "GPU_cleanup_called", "source_release_called"):
            self.assertIs(r[key], True)
        self.assertEqual(r["profile"]["features"], self.evidence["hardware_profile"]["features"])

    def test_r1_presented_event_does_not_retroactively_pass_failed_retirement(self):
        r = self.results[0]
        self.assertEqual(self.bundle["captures"][0]["software_verdict"], "STOP")
        self.assertEqual((r["state"], r["error"], r["cleanup_error"]), (9, -110, -110))
        self.assertEqual((r["presented"], r["kind"], r["buffer_releases"]), (1, 15, 0))
        self.assertIs(r["zero_copy"], True)
        self.assertIs(r["detach_acknowledged"], True)
        for key in ("restored_sync", "producer_released", "GPU_cleanup_called", "source_release_called",
                    "software_restored_pending_observer"):
            self.assertIs(r[key], False)
        self.assertIs(self.scope["r1_stays_failed"], True)

    def test_receive_timeline_actual_release_and_final_sync_are_not_flip_time(self):
        r = self.results[1]
        t = r["client_receive_timing"]
        self.assertEqual((t["clock_id"], t["event_clock_error"]), (1, 0))
        keys = ["presented_event_ns", "detach_request_ns", "detach_ack_ns", "role_request_begin_ns",
                "role_request_end_ns", "role_ack_ns", "release_event_ns", "final_sync_ack_ns"]
        for a, b in zip(keys, keys[1:]):
            self.assertLessEqual(t[a], t[b])
        delta = {"hold": t["detach_request_ns"] - t["presented_event_ns"],
                 "release_after_role_ack": t["release_event_ns"] - t["role_ack_ns"],
                 "release_after_role_request_end": t["release_event_ns"] - t["role_request_end_ns"],
                 "release_to_final_sync": t["final_sync_ack_ns"] - t["release_event_ns"]}
        self.assertEqual(delta, self.scope["receive_timing_deltas_ns"])
        self.assertEqual(delta["hold"], 8001574825)
        self.assertEqual(delta["release_after_role_ack"], 62423157)
        self.assertEqual(delta["release_after_role_request_end"], 63281750)
        self.assertEqual(delta["release_to_final_sync"], 596727)
        for key in ("detach_acknowledged", "roles_destroyed", "role_removed_acknowledged", "restored_sync"):
            self.assertIs(r[key], True)
        self.assertIs(r["replacement_presentation_observed"], False)
        self.assertIs(self.scope["last_server_busy_ref_identified"], False)

    def test_one_zero_copy_event_refresh_and_transform_are_not_cadence_or_orientation(self):
        r = self.results[1]
        self.assertEqual(r["kind"], 1 | 2 | 4 | 8)
        self.assertIs(r["zero_copy"], bool(r["kind"] & 8))
        self.assertEqual(r["refresh_ns"], 16666666)
        self.assertGreater(r["presentation_timestamp_ns"], 0)
        self.assertEqual(r["commit_geometry"], {"width": 1920, "height": 1080, "scale": 1,
                                               "transform": 1, "config_width": 1080, "config_height": 1920})
        self.assertIs(r["linear_xrgb"], True)
        self.assertEqual(r["producer_input_sha256"], self.scope["encoded_fixture_sha256"])
        self.assertEqual(r["decoded_sha256"], self.scope["decoded_reference_sha256"])
        self.assertIs(self.scope["actor_observer"]["corner_orientation_confirmed"], False)
        self.assertIs(self.scope["plane_identity_or_primary_vs_overlay_proven"], False)

    def test_actor_observation_and_scoped_positive_do_not_activate_generic_renderer(self):
        self.assertIs(self.evidence["one_paused_g1_frame_wayland_presented_and_retired"], True)
        for key in ("user_present", "clean_fullscreen_gradient_seen", "kiosk_returned_normal"):
            self.assertIs(self.scope["actor_observer"][key], True)
        self.assertIs(self.results[1]["software_restored_pending_observer"], True)
        for key in ("framebuffer_control_by_client", "service_or_master_control_by_client", "panel60_qualified"):
            self.assertIs(self.results[1][key], False)
        for key in ("streaming_qualified", "sustained_cadence_qualified", "overlays_qualified",
                    "end_to_end_60fps_qualified", "raw_actual_GPU_target_snapshots_available"):
            self.assertIs(self.scope[key], False)
        for key in ("scanout_qualified", "fps60_qualified", "generic_decoded_streaming_import_qualified"):
            self.assertIs(self.evidence[key], False)


if __name__ == "__main__":
    unittest.main()
