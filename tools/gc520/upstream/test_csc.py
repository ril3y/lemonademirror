# SPDX-License-Identifier: MIT
"""Saved synthetic CSC bytes/history only. No device or target execution."""
import hashlib
import json
from pathlib import Path
import unittest

from csc import measured_601_bgra

ROOT = Path(__file__).resolve().parent


def triplets(source):
    for y in range(8):
        for x in range(32):
            uv = 1024 + (y // 2) * 64 + 2 * (x // 2)
            yield source[256 + y * 64 + x], source[uv], source[uv + 1]


class SavedCsc(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.bundle = json.loads((ROOT / "csc-captures.json").read_text())
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())
        cls.records = cls.evidence["csc_captures"]

    def test_all_four_observed_targets_match_model_with_full_guards(self):
        self.assertEqual(len(self.bundle["captures"]), 4)
        for item, record in zip(self.bundle["captures"], self.records):
            raw = item["raw_result_json"].encode()
            self.assertEqual(hashlib.sha256(raw).hexdigest(), record["capture_sha256"])
            result = json.loads(raw)
            source = bytes.fromhex(result["actual_source_hex"])
            target = bytes.fromhex(result["actual_target_hex"])
            self.assertEqual(len(source), 4096)
            self.assertEqual(len(target), 4096)
            output = bytearray([0xA5]) * 4096
            for n, values in enumerate(triplets(source)):
                output[64 + n * 4:68 + n * 4] = bytes(measured_601_bgra(*values))
            self.assertEqual(output, target)
            for role, data in (("source", source), ("target", target)):
                self.assertEqual(hashlib.sha256(data).hexdigest(), record["buffers"][role]["sha256"])
            self.assertEqual(result["features"], self.evidence["hardware_profile"]["features"])

    def test_original_failures_and_new_primary_pass_stay_distinct(self):
        for item in self.bundle["captures"][:3]:
            result = json.loads(item["raw_result_json"])
            self.assertEqual(result["state"], 8)
            self.assertEqual(result["error"], -74)
            self.assertIs(result["pixel_match"], False)
        boundary = json.loads(self.bundle["captures"][3]["raw_result_json"])
        for key, value in {"case": 327684, "state": 7, "error": 0, "cleanup_error": 0,
                           "fence_status": 1, "readback_fini_error": 0, "bytes_compared": 8192}.items():
            self.assertEqual(boundary[key], value)
        self.assertIs(boundary["pixel_match"], True)
        self.assertEqual(self.records[3]["buffers"]["target"]["sha256"],
                         self.evidence["csc_primary_prediction"]["target_sha256"])

    def test_boundary_coverage_is_dense_but_not_exhaustive(self):
        result = json.loads(self.bundle["captures"][3]["raw_result_json"])
        values = list(triplets(bytes.fromhex(result["actual_source_hex"])))
        self.assertEqual(len(set(values)), 256)
        outside = sum(not (16 <= y <= 235 and 16 <= u <= 240 and 16 <= v <= 240)
                      for y, u, v in values)
        self.assertEqual(outside, 228)

    def test_frozen_alternative_and_rounding_discriminators(self):
        unseen = self.records[2]
        self.assertEqual(unseen["buffers"]["target"]["sha256"],
                         unseen["pre_capture_clamp_both_alternative_sha256"])
        # Targeted boundary fixture values distinguish the nearby bias models.
        self.assertEqual(measured_601_bgra(92, 129, 128)[0], 90)
        self.assertEqual(measured_601_bgra(58, 129, 128)[1], 48)
        self.assertEqual(measured_601_bgra(80, 128, 128), (75, 75, 75, 255))

    def test_fixed_csc_does_not_promote_import_or_composed_pipeline(self):
        self.assertTrue(self.evidence["owned_nv12_32x8_601_csc_qualified"])
        self.assertFalse(self.evidence["generic_csc_qualified"])
        self.assertFalse(self.evidence["generic_decoded_streaming_import_qualified"])
        self.assertFalse(self.evidence["scanout_qualified"])
        self.assertFalse(self.evidence["fps60_qualified"])
        for values in [(True, 0, 0), (-1, 0, 0), (0, 0, 256)]:
            with self.assertRaises(ValueError):
                measured_601_bgra(*values)


if __name__ == "__main__":
    unittest.main()
