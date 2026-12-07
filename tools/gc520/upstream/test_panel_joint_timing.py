# SPDX-License-Identifier: MIT
"""Saved short-burst joint-operation host timing, not a device benchmark."""
import hashlib
import json
import math
from pathlib import Path
import statistics
import unittest

ROOT = Path(__file__).resolve().parent


class PanelJointTimingResult(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (ROOT / "panel-joint-timing-result.json").read_bytes()
        cls.capture = json.loads(cls.raw)
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())
        cls.record = cls.evidence["panel_joint_timing_captures"][0]

    def test_complete_series_and_all_timestamp_equations(self):
        self.assertEqual(hashlib.sha256(self.raw).hexdigest(), self.record["capture_sha256"])
        self.assertEqual(self.capture["case"], 393219)
        for key in ("planned_jobs", "completed_jobs", "recorded_jobs"):
            self.assertEqual(self.capture[key], 17)
        self.assertEqual(self.capture["warmup_jobs"], 1)
        self.assertEqual(len(self.capture["samples"]), 17)
        previous = None
        for n, sample in enumerate(self.capture["samples"]):
            self.assertEqual(sample["ordinal"], n)
            self.assertEqual(sample["warmup"], n == 0)
            self.assertLessEqual(sample["start_ns"], sample["ioctl_return_ns"])
            self.assertLessEqual(sample["ioctl_return_ns"], sample["completion_ns"])
            self.assertEqual(sample["submit_to_completion_ns"], sample["completion_ns"] - sample["start_ns"])
            self.assertEqual(sample["completion_interval_ns"], sample["completion_ns"] - previous if previous is not None else 0)
            if previous is not None:
                self.assertGreaterEqual(sample["start_ns"], previous)
            previous = sample["completion_ns"]

    def test_statistics_recomputed_and_interval_mean_is_separate(self):
        samples = self.capture["samples"][1:]
        values = [s["submit_to_completion_ns"] for s in samples]
        intervals = [s["completion_interval_ns"] for s in samples]
        ordered = sorted(values)
        stats = self.record["statistics"]
        self.assertEqual(stats["count"], 16)
        self.assertEqual(stats["min_ns"], min(values))
        self.assertEqual(stats["median_twice_ns"], ordered[7] + ordered[8])
        self.assertEqual(stats["sum_ns"], sum(values))
        self.assertEqual(stats["sum_squared_ns2"], sum(x * x for x in values))
        self.assertEqual(stats["mean_ns_floor"], sum(values) // 16)
        self.assertEqual(stats["max_ns"], max(values))
        self.assertTrue(math.isclose(stats["sample_stddev_ns"], statistics.stdev(values), rel_tol=1e-12))
        self.assertTrue(math.isclose(stats["population_stddev_ns"], statistics.pstdev(values), rel_tol=1e-12))
        self.assertEqual(stats["interval_sum_ns"], sum(intervals))
        self.assertEqual(sum(intervals), 92511827)
        definitions = self.record["completion_interval_definitions"]
        self.assertEqual(definitions["all_16_recorded_gaps"]["mean_ns"], sum(intervals) / 16)
        self.assertEqual(definitions["15_measured_to_measured_gaps"]["count"], 15)
        self.assertEqual(definitions["15_measured_to_measured_gaps"]["mean_ns"], sum(intervals[1:]) / 15)
        self.assertEqual(stats["interval_median_twice_ns"], sum(sorted(intervals)[7:9]))
        self.assertEqual(stats["interval_max_ns"], max(intervals))
        self.assertEqual(self.capture["measured_summary"], {
            "count": 16, "min_ns": min(values), "mean_ns": sum(values) // 16, "max_ns": max(values)})

    def test_final_comparison_has_no_intermediate_frame_proof(self):
        result = self.capture["operation_result"]
        for key, value in {"case": 393218, "state": 7, "error": 0, "cleanup_error": 0,
                           "stage": 23, "fence_status": 1, "submit_attempts": 17,
                           "bands": 120, "packet_words": 1774, "bytes_compared": 16596992}.items():
            self.assertEqual(result[key], value)
        self.assertEqual(result["features"], self.evidence["hardware_profile"]["features"])
        expected = self.evidence["panel_joint_csc_rotation_captures"][0]["expected_buffers"]
        self.assertEqual([view["role"] for view in result["views"]], ["target", "source"])
        for view in result["views"]:
            self.assertEqual(view["bytes"], 8298496)
            self.assertEqual(view["crc32"], expected[view["role"]]["crc32"])
            self.assertIs(view["match"], True)
            self.assertEqual(view["mismatches"], 0)
            self.assertEqual(view["guard_mismatches"], 0)
            self.assertEqual(view["fini_error"], 0)
        self.assertIs(self.capture["intermediate_pixels_checked"], False)

    def test_lower_observed_mean_does_not_establish_bandwidth_or_pipeline_fps(self):
        self.assertEqual(self.capture["clock"], "CLOCK_MONOTONIC")
        self.assertEqual(self.capture["metric"], "host-submit-to-known-fence")
        self.assertIs(self.capture["gpu_hardware_time"], False)
        self.assertIs(self.capture["presentation_measured"], False)
        self.assertTrue(self.record["same_buffer_reuse"])
        self.assertEqual(self.record["queue_depth"], 1)
        self.assertFalse(self.record["sustained_or_thermal_qualified"])
        comparison = self.record["comparison_to_rgb_rotation"]
        self.assertFalse(comparison["controlled_comparison"])
        self.assertFalse(comparison["bandwidth_cause_established"])
        self.assertFalse(self.evidence["scanout_qualified"])
        self.assertFalse(self.evidence["fps60_qualified"])


if __name__ == "__main__":
    unittest.main()
