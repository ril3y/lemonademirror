# SPDX-License-Identifier: MIT
"""Saved single decoded-source/foreign-target RAM result; no target execution."""
import hashlib
import json
from pathlib import Path
import unittest
import zlib

ROOT = Path(__file__).resolve().parent


class NativeDecodedResult(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())
        cls.record = cls.evidence["native_decoded_captures"][0]
        cls.raw = (ROOT / cls.record["capture_path"]).read_bytes()
        cls.result = json.loads(cls.raw)

    def test_capture_identity_one_submit_two_imports_no_owned_gpu_storage(self):
        self.assertEqual(hashlib.sha256(self.raw).hexdigest(), self.record["capture_sha256"])
        for key, value in {"case": 524290, "state": 7, "stage": 16, "error": 0,
                           "cleanup_error": 0, "release_error": 0, "submit_attempts": 1,
                           "source_imports": 1, "target_imports": 1, "owned_GPU_allocations": 0,
                           "GPU_mappings": 0, "fence_status": 1, "packet_words": 1774,
                           "bands": 120, "bytes_compared": 11412992}.items():
            self.assertEqual(self.result[key], value)
        self.assertIs(self.result["fence_checked"], True)
        self.assertIs(self.result["pixel_match"], True)
        self.assertEqual(self.result["features"], self.evidence["hardware_profile"]["features"])

    def test_distinct_source_target_identity_and_padded_vs_active_geometry(self):
        source, owner = self.result["source"], self.result["owner"]
        self.assertNotEqual((source["storage_device"], source["storage_inode"]),
                            (owner["storage_device"], owner["storage_inode"]))
        self.assertEqual((source["width"], source["height"]), (1080, 1920))
        self.assertEqual(self.result["producer"]["metadata_width"], 1088)
        self.assertEqual(source["pitches"], [1088, 1088])
        self.assertEqual(source["offsets"], [0, 2088960])
        self.assertEqual(source["crop"], [0, 0, 1080, 1920])
        self.assertEqual((source["planes"], source["memories"], source["generation"]), (2, 1, 1))
        for key in ("dmabuf", "explicit_colorimetry", "bt601_limited", "producer_complete",
                    "lease_held_at_capture", "progressive", "square_pixels", "linear_caps"):
            self.assertIs(source[key], True)
        self.assertLessEqual(source["offsets"][1] + 1088 * 960,
                             source["memory_offset"] + source["memory_bytes"])
        self.assertLessEqual(source["memory_offset"] + source["memory_bytes"], source["fd_bytes"])
        self.assertEqual(source["fd_bytes"], 3657728)
        self.assertEqual(source["memory_bytes"], 3655712)
        self.assertEqual((owner["width"], owner["height"], owner["bpp"], owner["pitch"]),
                         (1920, 1081, 32, 7680))
        self.assertEqual(owner["logical_bytes"], 8302080)
        self.assertEqual(owner["fd_bytes"], 8302592)
        self.assertEqual(self.result["bytes_compared"], 3110400 + owner["fd_bytes"])

    def test_extended_target_crc_uses_frozen_expected_reference_not_actual_sha(self):
        prior = self.evidence["decoded_paused_frame_contract"]["expected_buffers"]
        self.assertEqual(self.record["target_expected_reference_base"], prior["target"])
        self.assertEqual(prior["target"]["bytes"], 8298496)
        self.assertEqual(prior["target"]["crc32"], 4004207176)
        expected_crc = zlib.crc32(b"\xa5" * 4096, prior["target"]["crc32"])
        self.assertEqual(expected_crc, 1755748580)
        self.assertEqual(self.result["owner"]["view"]["crc32"], expected_crc)
        self.assertEqual(self.result["source_crc32"], prior["decoded"]["crc32"])
        self.assertEqual(self.result["producer"]["decoded_sha256"], prior["decoded"]["sha256"])
        self.assertEqual(self.result["producer"]["input_sha256"], self.record["fixture_sha256"])
        fixture = ROOT / self.record["fixture_path"]
        self.assertEqual(hashlib.sha256(fixture.read_bytes()).hexdigest(), self.record["fixture_sha256"])
        self.assertEqual(8302592 - 64 - 1920 * 1080 * 4, 8128)
        self.assertIs(self.record["raw_actual_target_snapshots_available"], False)
        self.assertIs(self.record["actual_target_sha256_retained"], False)

    def test_owner_readback_source_unchanged_epochs_and_known_complete_cleanup(self):
        self.assertIs(self.result["source_unchanged"], True)
        self.assertEqual(self.result["source_reads"], 2)
        owner, producer = self.result["owner"], self.result["producer"]
        for key in ("allocations", "mappings", "exports", "write_start", "write_end", "read_start", "read_end"):
            self.assertEqual(owner[key], 1)
        self.assertEqual(owner["view"]["bytes"], 8302592)
        for key in ("mismatches", "guard_mismatches"):
            self.assertEqual(owner["view"][key], 0)
        self.assertIs(owner["view"]["match"], True)
        self.assertEqual(owner["view"]["samples"], [])
        for key in ("read_start", "read_end", "readbacks"):
            self.assertEqual(producer[key], 2)
        for key in ("sync_error", "unmap_error", "stop_error"):
            self.assertEqual(producer[key], 0)
        for key in ("acquire_attempted", "release_called", "released"):
            self.assertIs(producer[key], True)
        self.assertIs(self.record["successful_sync_alone_is_not_cache_maintenance_proof"], True)

    def test_single_paused_combined_ram_tuple_is_not_streaming_or_scanout(self):
        self.assertIs(self.evidence["one_paused_g1_frame_to_mxsfb_foreign_destination_ram_qualified"], True)
        self.assertEqual(self.result["scope"], "one-paused-decoded-frame-to-native-mxsfb-DMA-RAM")
        for key in ("framebuffer_created", "display_control_requested", "scanout", "gpu_qualified"):
            self.assertIs(self.result[key], False)
        for key in ("physical_cma_contiguity_proven", "streaming_qualified", "timing_measured",
                    "presentation_measured", "end_to_end_60fps_qualified"):
            self.assertIs(self.record[key], False)
        for key in ("generic_decoded_streaming_import_qualified", "scanout_qualified", "fps60_qualified"):
            self.assertIs(self.evidence[key], False)


if __name__ == "__main__":
    unittest.main()
