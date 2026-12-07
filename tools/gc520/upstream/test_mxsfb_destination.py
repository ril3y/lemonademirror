# SPDX-License-Identifier: MIT
"""Saved private foreign-destination RAM proof and expected CPU vectors only."""
import hashlib
import json
from pathlib import Path
import unittest
import zlib

from test_panel_joint_csc_rotation import expected_buffers

ROOT = Path(__file__).resolve().parent


class MxsfbDestination(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())
        cls.record = cls.evidence["mxsfb_destination_captures"][0]
        cls.raw = (ROOT / cls.record["capture_path"]).read_bytes()
        cls.result = json.loads(cls.raw)
        source, target = expected_buffers()  # CPU reconstruction, never GPU snapshots.
        target.extend(b"\xa5" * 4096)
        cls.expected = {"source": source, "target": target}

    def test_saved_identity_known_fence_and_complete_comparison_reports(self):
        self.assertEqual(hashlib.sha256(self.raw).hexdigest(), self.record["capture_sha256"])
        r = self.result
        self.assertIs(r["synthetic"], False)
        for key, value in {"case": 524289, "state": 7, "stage": 26, "error": 0,
                           "cleanup_error": 0, "submit_attempts": 1, "fence_status": 1,
                           "packet_words": 1774, "bands": 120, "bytes_compared": 16601088}.items():
            self.assertEqual(r[key], value)
        self.assertIs(r["fence_checked"], True)
        self.assertIs(r["pixel_match"], True)
        self.assertEqual(r["features"], self.evidence["hardware_profile"]["features"])
        self.assertEqual(len(r["views"]), 2)
        for view, role in zip(r["views"], ("target", "source")):
            expected = self.record["expected_buffers"][role]
            self.assertEqual(view["bytes"], expected["bytes"])
            self.assertEqual(view["crc32"], expected["crc32"])
            self.assertIs(view["match"], True)
            for key in ("mismatches", "guard_mismatches", "fini_error"):
                self.assertEqual(view[key], 0)
            self.assertEqual(view["samples"], [])

    def test_logical_exported_active_extents_and_full_guards_are_distinct(self):
        allocation = self.result["allocation"]
        self.assertEqual(allocation, {"width": 1920, "height": 1081, "bpp": 32,
                                      "pitch": 7680, "logical_size": 8302080, "flags": 0})
        logical = allocation["height"] * allocation["pitch"]
        self.assertEqual(logical, allocation["logical_size"])
        self.assertEqual((logical + 4095) // 4096 * 4096, 8302592)
        self.assertEqual(self.result["fd_bytes"], 8302592)
        geometry = self.record["geometry"]
        self.assertEqual(geometry["active_bytes"], 1920 * 1080 * 4)
        self.assertEqual(geometry["active_offset"], 64)
        self.assertEqual(geometry["guard_bytes"], 8302592 - 1920 * 1080 * 4)
        target = self.expected["target"]
        self.assertEqual(target[:64], b"\xa5" * 64)
        self.assertEqual(target[64 + 1920 * 1080 * 4:], b"\xa5" * 8128)
        self.assertEqual(len(target) - logical, 512)
        self.assertEqual(sum(v["bytes"] for v in self.result["views"]), 16601088)

    def test_reconstructed_expected_source_and_csc_ccw_target_hashes(self):
        for role, data in self.expected.items():
            record = self.record["expected_buffers"][role]
            self.assertEqual(len(data), record["bytes"])
            self.assertEqual(hashlib.sha256(data).hexdigest(), record["sha256"])
            self.assertEqual(zlib.crc32(data), record["crc32"])
        self.assertEqual(zlib.crc32(self.expected["target"]), 769486069)
        self.assertEqual(zlib.crc32(self.expected["source"]), 1748131220)
        self.assertIs(self.record["readback"]["raw_actual_snapshots_available"], False)
        self.assertIs(self.record["readback"]["actual_buffer_sha256_retained"], False)

    def test_export_import_owner_mapping_epochs_and_owned_source(self):
        result = self.result
        self.assertIs(result["source_owned"], True)
        self.assertIs(result["owner_readback"], True)
        self.assertIs(result["target_importer_mapped"], False)
        for key in ("source_allocations", "source_mappings", "owner_allocations", "owner_mappings",
                    "prime_exports", "prime_imports", "write_start", "write_end", "read_start", "read_end"):
            self.assertEqual(result[key], 1)
        self.assertGreater(result["storage_inode"], 0)
        self.assertIs(self.record["readback"]["target_importer_cpu_prep_used"], False)
        self.assertIs(self.record["readback"]["successful_sync_alone_is_not_cache_maintenance_proof"], True)

    def test_private_ram_tuple_does_not_promote_framebuffer_or_physical_cma(self):
        self.assertIs(self.evidence["one_owned_nv12_mxsfb_foreign_destination_ram_qualified"], True)
        self.assertEqual(self.result["scope"], "mxsfb-native-DMA-foreign-destination-RAM")
        for key in ("framebuffer_created", "display_control_requested", "scanout", "gpu_qualified"):
            self.assertIs(self.result[key], False)
        for key in ("physical_cma_contiguity_proven", "decoded_producer_recombined", "timing_measured",
                    "staged_source_is_exact_live_dirty_kernel_provenance", "end_to_end_60fps_qualified"):
            self.assertIs(self.record[key], False)
        for key in ("scanout_qualified", "fps60_qualified", "generic_decoded_streaming_import_qualified"):
            self.assertIs(self.evidence[key], False)
        self.assertIs(self.record["node_is_historical_evidence_not_runtime_selector"], True)


if __name__ == "__main__":
    unittest.main()
