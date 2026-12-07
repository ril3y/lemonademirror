# SPDX-License-Identifier: MIT
"""Saved 32-frame correctness/turnover and optional host software decode only."""
from collections import Counter
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import unittest
import zlib

ROOT = Path(__file__).resolve().parent
FFMPEG = shutil.which("ffmpeg")
FFPROBE = shutil.which("ffprobe")


class Stream32Capture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())
        cls.record = cls.evidence["decoded_stream32_captures"][0]
        cls.raw = (ROOT / "stream32-result.json").read_bytes()
        cls.result = json.loads(cls.raw)
        cls.contract_raw = (ROOT / cls.record["contract_path"]).read_bytes()
        cls.contract = json.loads(cls.contract_raw)

    def test_frozen_corpus_and_every_frame_identity_and_comparison(self):
        self.assertEqual(hashlib.sha256(self.raw).hexdigest(), self.record["capture_sha256"])
        self.assertEqual(hashlib.sha256(self.contract_raw).hexdigest(), self.record["contract_sha256"])
        self.assertEqual(self.result["case"], 458754)
        self.assertEqual(self.result["state"], 7)
        self.assertEqual(self.result["error"], 0)
        self.assertEqual(self.result["cleanup_error"], 0)
        self.assertEqual(len(self.result["frames"]), 32)
        self.assertEqual(len(self.contract["frames"]), 32)
        self.assertEqual(self.result["bytes_compared"], 32 * 11408896)
        self.assertEqual(len({f["source_sha256"] for f in self.result["frames"]}), 32)
        self.assertEqual(len({f["target_sha256"] for f in self.contract["frames"]}), 32)
        self.assertEqual(len({f["target_crc32"] for f in self.contract["frames"]}), 32)
        for n, (frame, predicted) in enumerate(zip(self.result["frames"], self.contract["frames"])):
            for key in ("index", "generation", "pts_ns", "source_sha256", "source_crc32", "target_crc32"):
                self.assertEqual(frame[key], predicted[key])
            self.assertEqual(frame["index"], n)
            self.assertEqual(frame["generation"], n + 1)
            self.assertEqual(frame["pts_ns"], n * 1000000000 // 60)
            for key, value in {"state": 7, "error": 0, "cleanup_error": 0, "producer_release_error": 0,
                               "submit_attempts": 1, "prime_imports": 1, "owned_allocations": 1,
                               "target_mappings": 1, "fence_status": 1, "packet_words": 1774,
                               "bands": 120, "bytes_compared": 11408896,
                               "target_mismatches": 0, "target_guard_mismatches": 0}.items():
                self.assertEqual(frame[key], value)
            for key in ("fence_checked", "pixel_match", "source_unchanged"):
                self.assertIs(frame[key], True)
            self.assertEqual(frame["features"], self.evidence["hardware_profile"]["features"])

    def test_storage_turnover_uses_actual_storage_identity_not_fd_numbers(self):
        counts = Counter((f["source"]["storage_device"], f["source"]["storage_inode"])
                         for f in self.result["frames"])
        self.assertEqual(len(counts), 11)
        self.assertEqual(len(self.result["frames"]) - len(counts), 21)
        self.assertEqual(max(counts.values()), 3)
        self.assertEqual(Counter(counts.values()), {3: 10, 2: 1})
        self.assertEqual(self.result["unique_storage"], len(counts))
        self.assertEqual(self.result["reused_storage_frames"], 32 - len(counts))
        self.assertEqual(self.record["turnover"]["unique_storages"], len(counts))
        self.assertEqual(self.record["turnover"]["frames_reusing_prior_storage"], 21)
        self.assertEqual(self.record["turnover"]["max_uses_per_storage"], 3)

    def test_source_lease_generations_and_producer_eos_cleanup(self):
        for frame in self.result["frames"]:
            source = frame["source"]
            self.assertEqual(source["local_generation"], 1)  # New DRM namespace each frame.
            self.assertEqual(source["pitches"], [1088, 1088])
            self.assertEqual(source["crop"], [0, 0, 1080, 1920])
            self.assertEqual(source["plane_count"], 2)
            self.assertEqual(source["memory_count"], 1)
            self.assertIs(source["lease_held_at_capture"], True)
            self.assertIs(source["producer_complete"], True)
            self.assertIs(source["bt601_limited"], True)
            end = source["memory_offset"] + source["memory_bytes"]
            self.assertLessEqual(end, source["fd_bytes"])
            self.assertGreaterEqual(source["offsets"][1], source["offsets"][0] + 1088 * 1920)
            self.assertLessEqual(source["offsets"][1] + 1088 * 960, end)
        producer = self.result["producer"]
        for key in ("pushed", "pulled", "released_samples", "release_calls"):
            self.assertEqual(producer[key], 32)
        for key in ("read_start", "read_end", "readbacks"):
            self.assertEqual(producer[key], 64)
        for key in ("sync_error", "unmap_error", "stop_error"):
            self.assertEqual(producer[key], 0)
        self.assertIs(producer["eos"], True)
        self.assertIs(producer["finished"], True)
        self.assertIs(producer["active"], False)
        self.assertEqual(producer["input_sha256"], self.contract["encoded_sha256"])

    @unittest.skipUnless(FFMPEG and FFPROBE, "Host FFmpeg/ffprobe needed for optional software corpus decode")
    def test_software_only_32_frame_decode_matches_frozen_sources(self):
        fixture = ROOT / self.record["fixture_path"]
        self.assertEqual(hashlib.sha256(fixture.read_bytes()).hexdigest(), self.contract["encoded_sha256"])
        raw = subprocess.run([FFMPEG, "-nostdin", "-v", "error", "-filter_threads", "1", "-threads", "1",
                              "-hwaccel", "none", "-c:v", "h264", "-f", "h264", "-protocol_whitelist", "file,pipe",
                              "-i", str(fixture), "-frames:v", "32", "-an", "-sn", "-dn", "-fps_mode", "passthrough",
                              "-pix_fmt", "nv12", "-c:v", "rawvideo", "-threads", "1", "-f", "rawvideo", "pipe:1"],
                             check=True, capture_output=True, timeout=60).stdout
        self.assertEqual(len(raw), 99532800)
        self.assertEqual(hashlib.sha256(raw).hexdigest(), self.contract["decoded_sha256"])
        for n, frame in enumerate(self.contract["frames"]):
            data = memoryview(raw)[n * 3110400:(n + 1) * 3110400]
            self.assertEqual(hashlib.sha256(data).hexdigest(), frame["source_sha256"])
            self.assertEqual(zlib.crc32(data), frame["source_crc32"])
        probe = subprocess.run([FFPROBE, "-v", "error", "-f", "h264", "-protocol_whitelist", "file,pipe",
                                "-count_frames", "-show_streams", "-of", "json", str(fixture)],
                               check=True, capture_output=True, text=True, timeout=60)
        stream = json.loads(probe.stdout)["streams"][0]
        self.assertEqual(int(stream["nb_read_frames"]), 32)
        self.assertEqual(stream["profile"], "High")
        self.assertEqual(stream["level"], 42)
        self.assertEqual(stream["has_b_frames"], 0)
        # ffprobe r_frame_rate is an estimate, not the corpus nominal-rate contract.
        self.assertEqual(self.contract["nominal_rate"], [60, 1])
        self.assertEqual(stream["color_range"], "tv")
        for key in ("color_space", "color_primaries", "color_transfer"):
            self.assertEqual(stream[key], "smpte170m")

    def test_diagnostic_wall_and_nominal_rate_do_not_establish_throughput(self):
        self.assertEqual(self.result["finished_ns"] - self.result["started_ns"], 13304012720)
        self.assertEqual(self.record["wall_interval"]["ns"], 13304012720)
        self.assertEqual(self.result["nominal_input_rate"], [60, 1])
        self.assertIs(self.result["throughput_measured"], False)
        self.assertIs(self.result["retained_target"], False)
        self.assertIs(self.result["per_frame_full_pixels_checked"], True)
        self.assertIs(self.result["scanout"], False)
        self.assertTrue(self.evidence["decoded_32_distinct_all_idr_pool_turnover_qualified"])
        self.assertFalse(self.evidence["retained_target_streaming_qualified"])
        self.assertFalse(self.evidence["generic_decoded_streaming_import_qualified"])
        self.assertFalse(self.evidence["fps60_qualified"])


if __name__ == "__main__":
    unittest.main()
