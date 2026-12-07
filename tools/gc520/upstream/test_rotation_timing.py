# SPDX-License-Identifier: MIT
"""Saved host timing arithmetic only; never a GPU or throughput benchmark."""
import hashlib
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parent


class RotationTimingResult(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (ROOT / "rotation-timing-result.json").read_bytes()
        cls.capture = json.loads(cls.raw)
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())
        cls.record = cls.evidence["rotation_timing_captures"][0]

    def test_identity_complete_series_and_timestamp_equations(self):
        self.assertEqual(hashlib.sha256(self.raw).hexdigest(), self.record["capture_sha256"])
        self.assertEqual(self.capture["case"], 262147)
        self.assertEqual(self.capture["planned_jobs"], 17)
        self.assertEqual(self.capture["completed_jobs"], 17)
        self.assertEqual(self.capture["recorded_jobs"], 17)
        self.assertEqual(self.capture["warmup_jobs"], 1)
        samples = self.capture["samples"]
        self.assertEqual(len(samples), 17)
        previous = None
        for ordinal, sample in enumerate(samples):
            self.assertEqual(sample["ordinal"], ordinal)
            self.assertEqual(sample["warmup"], ordinal == 0)
            self.assertLessEqual(sample["start_ns"], sample["ioctl_return_ns"])
            self.assertLessEqual(sample["ioctl_return_ns"], sample["completion_ns"])
            self.assertEqual(sample["submit_to_completion_ns"], sample["completion_ns"] - sample["start_ns"])
            interval = sample["completion_ns"] - previous if previous is not None else 0
            self.assertEqual(sample["completion_interval_ns"], interval)
            if previous is not None:
                self.assertGreaterEqual(sample["start_ns"], previous)
            previous = sample["completion_ns"]

    def test_statistics_exclude_warmup_and_preserve_integer_mean(self):
        measured = [s["submit_to_completion_ns"] for s in self.capture["samples"][1:]]
        ordered = sorted(measured)
        stats = self.record["statistics"]
        self.assertEqual(stats["count"], 16)
        self.assertEqual(stats["min_ns"], min(measured))
        self.assertEqual(stats["median_twice_ns"], ordered[7] + ordered[8])
        self.assertEqual(stats["sum_ns"], sum(measured))
        self.assertEqual(stats["mean_ns_floor"], sum(measured) // 16)
        self.assertEqual(stats["max_ns"], max(measured))
        self.assertEqual(stats["warmup_ns"], self.capture["samples"][0]["submit_to_completion_ns"])
        summary = self.capture["measured_summary"]
        self.assertEqual(summary, {"count": 16, "min_ns": min(measured),
                                   "mean_ns": sum(measured) // 16, "max_ns": max(measured)})

    def test_final_full_comparison_is_not_intermediate_frame_proof(self):
        result = self.capture["operation_result"]
        self.assertEqual(result["state"], 7)
        self.assertEqual(result["error"], 0)
        self.assertEqual(result["cleanup_error"], 0)
        self.assertEqual(result["submit_attempts"], 17)
        self.assertEqual(result["fence_status"], 1)
        self.assertEqual(result["bytes_compared"], 16596992)
        expected = self.evidence["owned_panel_rotation_captures"][0]["expected_buffers"]
        self.assertEqual([view["role"] for view in result["views"]], ["target", "source"])
        for view in result["views"]:
            self.assertEqual(view["bytes"], 8298496)
            self.assertEqual(view["crc32"], expected[view["role"]]["crc32"])
            self.assertEqual(view["mismatches"], 0)
            self.assertEqual(view["guard_mismatches"], 0)
            self.assertEqual(view["fini_error"], 0)
            self.assertIs(view["match"], True)
        self.assertIs(self.capture["intermediate_pixels_checked"], False)

    def test_host_component_metric_does_not_promote_end_to_end_fps(self):
        self.assertEqual(self.capture["clock"], "CLOCK_MONOTONIC")
        self.assertEqual(self.capture["metric"], "host-submit-to-known-fence")
        self.assertIs(self.capture["gpu_hardware_time"], False)
        self.assertIs(self.capture["presentation_measured"], False)
        self.assertTrue(self.record["same_buffer_reuse"])
        self.assertEqual(self.record["queue_depth"], 1)
        self.assertFalse(self.record["sustained_or_thermal_qualified"])
        self.assertFalse(self.record["end_to_end_60fps_qualified"])
        self.assertFalse(self.evidence["fps60_qualified"])
        self.assertFalse(self.evidence["scanout_qualified"])


if __name__ == "__main__":
    unittest.main()
