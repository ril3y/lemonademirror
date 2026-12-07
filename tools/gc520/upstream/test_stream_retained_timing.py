# SPDX-License-Identifier: MIT
"""Replay saved retained-target host timing; no devices or target execution."""
from collections import Counter
import hashlib
import json
from pathlib import Path
import statistics
import unittest

ROOT = Path(__file__).resolve().parent
STAGES = {
    "acquisition": ("acquire_start_ns", "acquired_ns"),
    "import_build": ("acquired_ns", "ready_ns"),
    "submit_ioctl": ("submitted_ns", "submit_return_ns"),
    "submit_to_known_fence": ("submitted_ns", "completed_ns"),
    "known_fence_to_retired": ("completed_ns", "retired_ns"),
    "acquire_to_retired": ("acquire_start_ns", "retired_ns"),
}


class RetainedStreamTiming(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())
        cls.record = cls.evidence["retained_stream_timing_captures"][0]
        cls.raw = (ROOT / cls.record["capture_path"]).read_bytes()
        cls.result = json.loads(cls.raw)
        contract = (ROOT / cls.record["corpus_contract_path"]).read_bytes()
        assert hashlib.sha256(contract).hexdigest() == cls.record["corpus_contract_sha256"]
        cls.contract = json.loads(contract)

    def test_identity_endpoints_checked_middle_pixels_explicitly_unchecked(self):
        self.assertEqual(hashlib.sha256(self.raw).hexdigest(), self.record["capture_sha256"])
        self.assertEqual(self.result["case"], 458755)
        self.assertEqual(self.result["state"], 7)
        self.assertEqual(self.result["diagnostic_frames"], 2)
        self.assertEqual(self.result["bytes_compared"], 22817792)
        self.assertEqual(len(self.result["frames"]), 32)
        for i, (frame, expected) in enumerate(zip(self.result["frames"], self.contract["frames"])):
            checked = i in (0, 31)
            for key in ("checked", "pixel_match", "source_unchanged"):
                self.assertIs(frame[key], checked)
            self.assertEqual(frame["source_crc"], expected["source_crc32"] if checked else 0)
            self.assertEqual(frame["target_crc"], expected["target_crc32"] if checked else 0)
            self.assertEqual(frame["mismatches"], 0)  # Not a pixel check when checked=False.
            self.assertEqual(frame["guard_mismatches"], 0)
            self.assertEqual(frame["pts_ns"], expected["pts_ns"])
            self.assertEqual(frame["index"], i)
            self.assertEqual(frame["generation"], i + 1)
            self.assertIs(frame["fence_checked"], True)
            self.assertEqual(frame["fence_status"], 1)
            for key in ("error", "cleanup_error"):
                self.assertEqual(frame[key], 0)
        self.assertIs(self.result["all_frame_pixels_checked"], False)
        self.assertIs(self.record["raw_actual_target_snapshots_available"], False)

    def test_monotonic_clocks_and_all_middle_stage_statistics(self):
        previous = self.result["start_ns"]
        for frame in self.result["frames"]:
            for key in ("acquire_start_ns", "acquired_ns", "ready_ns", "submitted_ns",
                        "submit_return_ns", "completed_ns", "retired_ns"):
                value = frame[key]
                self.assertIs(type(value), int)
                self.assertLessEqual(previous, value)
                self.assertLessEqual(value, self.result["end_ns"])
                previous = value
        self.assertEqual(self.result["measured_indices"], [1, 30])
        for name, (start, end) in STAGES.items():
            values = [f[end] - f[start] for f in self.result["frames"][1:31]]
            self.assert_statistics(name, values)
        whole = self.record["metrics"]["acquire_to_retired"]
        self.assertEqual(whole["sum_ns"], 216120775)
        self.assertEqual(whole["max_ns"], 8540883)
        self.assertEqual(self.record["metrics"]["submit_to_known_fence"]["sum_ns"], 191152747)

    def assert_statistics(self, name, values):
        recorded = self.record["metrics"][name]
        expected = {"n": len(values), "sum_ns": sum(values), "min_ns": min(values),
                    "max_ns": max(values), "median_ns": statistics.median(values),
                    "mean_ns": statistics.mean(values),
                    "intervals_over_1_60s": sum(v * 60 > 1000000000 for v in values)}
        self.assertEqual(recorded, expected)

    def test_completion_gaps_exclude_diagnostic_zero_to_one(self):
        frames = self.result["frames"]
        values = [frames[i]["completed_ns"] - frames[i - 1]["completed_ns"] for i in range(2, 31)]
        self.assert_statistics("completion_intervals", values)
        self.assertEqual(len(values), 29)
        self.assertEqual(sum(values), 209143497)
        self.assertEqual(max(values), 8534507)
        excluded = frames[1]["completed_ns"] - frames[0]["completed_ns"]
        self.assertGreater(excluded, 1000000000 // 60)
        for frame in frames[1:31]:
            self.assertLessEqual(frame["submit_return_ns"] - frame["submitted_ns"],
                                 frame["completed_ns"] - frame["submitted_ns"])

    def test_retained_target_fresh_import_totals_source_turnover_and_cleanup(self):
        result = self.result
        self.assertIs(result["retained_target"], True)
        self.assertEqual(result["allocated"], 1)
        self.assertEqual(result["mapped"], 1)
        for key in ("planned", "attempted", "completed", "retired", "imports", "releases"):
            self.assertEqual(result[key], 32)
        self.assertIs(result["finish_called"], True)
        self.assertEqual(result["features"], self.evidence["hardware_profile"]["features"])
        for key in ("error", "cleanup_error"):
            self.assertEqual(result[key], 0)
        counts = Counter((f["source"]["storage_device"], f["source"]["storage_inode"])
                         for f in result["frames"])
        self.assertEqual(len(counts), 11)
        self.assertEqual(32 - len(counts), 21)
        self.assertEqual(Counter(counts.values()), {3: 10, 2: 1})
        self.assertEqual(result["unique"], 11)
        self.assertEqual(result["reused"], 21)
        for frame in result["frames"]:
            source = frame["source"]
            self.assertEqual(source["local_generation"], 1)
            self.assertEqual(source["pitches"], [1088, 1088])
            self.assertEqual(source["offsets"], [0, 2088960])
            self.assertEqual(source["crop"], [0, 0, 1080, 1920])
            for key in ("lease_held_at_capture", "producer_complete", "dmabuf", "bt601_limited"):
                self.assertIs(source[key], True)
        producer = result["producer"]
        for key in ("pushed", "pulled", "released_samples", "release_calls"):
            self.assertEqual(producer[key], 32)
        for key in ("read_start", "read_end", "readbacks"):
            self.assertEqual(producer[key], 4)
        for key in ("sync_error", "unmap_error", "stop_error"):
            self.assertEqual(producer[key], 0)
        self.assertIs(producer["eos"], True)
        self.assertIs(producer["finished"], True)
        self.assertIs(producer["active"], False)
        self.assertEqual(producer["input_sha256"], self.contract["encoded_sha256"])

    def test_host_budget_is_not_presentation_or_sustained_stream_qualification(self):
        self.assertIs(self.evidence["retained_target_32_idr_host_latency_measured"], True)
        for key in ("retained_target_streaming_qualified", "generic_decoded_streaming_import_qualified",
                    "scanout_qualified", "fps60_qualified"):
            self.assertIs(self.evidence[key], False)
        for key in ("scanout", "presentation_measured", "isolated_gpu_time", "gpu_qualified"):
            self.assertIs(self.result[key], False)
        self.assertIs(self.record["decode_throughput_separately_measured"], False)
        self.assertIs(self.record["end_to_end_60fps_qualified"], False)
        self.assertEqual(self.result["end_ns"] - self.result["start_ns"], 1102297582)
        self.assertEqual(self.result["nominal_input_rate"], [60, 1])
        self.assertEqual(self.record["metrics"]["completion_intervals"]["intervals_over_1_60s"], 0)


if __name__ == "__main__":
    unittest.main()
