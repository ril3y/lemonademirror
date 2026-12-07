# SPDX-License-Identifier: MIT
"""Saved synthetic A2b arena replay, never a V4L2/DRM/device test."""
import hashlib
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parent


class ForeignArenaCapture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (ROOT / "foreign-copy-capture.json").read_bytes()
        cls.capture = json.loads(cls.raw)
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())
        cls.record = cls.evidence["foreign_allocator_captures"][0]

    def test_complete_capture_and_buffers_match_prior_frozen_copy(self):
        self.assertEqual(hashlib.sha256(self.raw).hexdigest(), self.record["capture_sha256"])
        # Expected hashes predate this foreign run: accepted A2a COPY fixtures.
        expected = self.evidence["prime_captures"][0]["buffers"]
        for role in ("source", "target"):
            data = bytes.fromhex(self.capture["actual_" + role + "_hex"])
            self.assertEqual(len(data), 4096)
            self.assertEqual(hashlib.sha256(data).hexdigest(), expected[role]["sha256"])
        self.assertEqual(self.capture["features"], self.evidence["hardware_profile"]["features"])

    def test_known_completion_and_foreign_sync_epochs(self):
        c = self.capture
        for name, expected in {"case": 196610, "state": 7, "error": 0,
                               "cleanup_error": 0, "fence_status": 1,
                               "foreign_stage": 11, "prime_exports": 1,
                               "prime_imports": 1, "foreign_sync_error": 0}.items():
            self.assertEqual(c[name], expected)
        self.assertIs(c["pixel_match"], True)
        self.assertIs(c["fence_checked"], True)
        for name in ("foreign_write_start", "foreign_write_end", "foreign_read_start", "foreign_read_end"):
            self.assertEqual(c[name], 1)

    def test_logical_plane_length_is_not_an_nv12_frame_claim(self):
        c = self.capture
        self.assertEqual(c["prime_scope"], "foreign-v4l2-unqueued-source")
        self.assertEqual(c["foreign_allocator"], "hantro-v4l2-vb2-dma-contig")
        self.assertEqual(c["allocation_sizeimage"], 7200)
        self.assertEqual(c["allocation_plane_bytes"], 7200)
        self.assertEqual(c["arena_bytes"], 4096)
        self.assertEqual(c["arena_format"], "AR24")
        self.assertIs(c["decoder_started"], False)
        self.assertIs(c["scanout"], False)
        self.assertIs(c["gpu_qualified"], False)
        self.assertTrue(self.evidence["foreign_allocator_prefix_copy_qualified"])
        self.assertFalse(self.evidence["generic_decoded_streaming_import_qualified"])
        self.assertFalse(self.evidence["fps60_qualified"])

    def test_prior_client_aborts_are_preserved(self):
        self.assertEqual(len(self.record["preceding_aborts"]), 2)
        for abort in self.record["preceding_aborts"]:
            self.assertEqual(abort["recorded_state"], 8)
            self.assertEqual(abort["recorded_error"], -95)
            self.assertEqual(abort["prime_imports"], 0)
            self.assertEqual(abort["prime_exports"], 0)


if __name__ == "__main__":
    unittest.main()
