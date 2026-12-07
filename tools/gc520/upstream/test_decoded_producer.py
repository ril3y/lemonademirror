# SPDX-License-Identifier: MIT
"""Saved paused-frame import and optional HOST software-fixture checks only."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import unittest
import zlib

from csc import measured_601_bgra

ROOT = Path(__file__).resolve().parent
FFMPEG = shutil.which("ffmpeg")
FFPROBE = shutil.which("ffprobe")


class DecodedProducerCapture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())
        cls.bundle = json.loads((ROOT / "decoded-producer-captures.json").read_text())
        cls.results = [json.loads(item["raw_result_json"]) for item in cls.bundle["captures"]]
        cls.contract = cls.evidence["decoded_paused_frame_contract"]

    def test_exact_raw_records_and_successful_single_import(self):
        self.assertEqual(len(self.results), 3)
        for item, record in zip(self.bundle["captures"], self.evidence["decoded_producer_captures"]):
            self.assertEqual(hashlib.sha256(item["raw_result_json"].encode()).hexdigest(), record["capture_sha256"])
        result = self.results[-1]
        for key, value in {"case": 458753, "state": 7, "error": 0, "cleanup_error": 0,
                           "producer_release_error": 0, "stage": 22, "producer_stage": 8,
                           "submit_attempts": 1, "prime_imports": 1, "owned_allocations": 1,
                           "target_mappings": 1, "fence_status": 1, "packet_words": 1774,
                           "bands": 120, "bytes_compared": 11408896}.items():
            self.assertEqual(result[key], value)
        self.assertIs(result["pixel_match"], True)
        self.assertIs(result["source_unchanged"], True)
        self.assertEqual(result["target_mismatches"], 0)
        self.assertEqual(result["target_guard_mismatches"], 0)
        self.assertEqual(result["features"], self.evidence["hardware_profile"]["features"])

    def test_live_descriptor_is_not_the_owned_fixture_layout(self):
        result = self.results[-1]
        source, producer = result["source"], result["producer"]
        self.assertEqual((source["width"], source["height"]), (1080, 1920))
        self.assertEqual(source["metadata_width"], 1088)
        self.assertEqual(source["pitches"], [1088, 1088])
        self.assertEqual(source["offsets"], [0, 2088960])
        self.assertEqual(source["crop"], [0, 0, 1080, 1920])
        self.assertEqual(source["plane_count"], 2)
        self.assertEqual(source["memory_count"], 1)
        self.assertEqual(source["modifier"], 0)
        self.assertLessEqual(source["memory_offset"] + source["memory_bytes"], source["fd_bytes"])
        self.assertLessEqual(source["offsets"][1] + 1088 * 960, source["memory_offset"] + source["memory_bytes"])
        for field in ("producer_complete", "dmabuf", "bt601_limited", "explicit_colorimetry"):
            self.assertIs(source[field], True)
        self.assertIs(result["cpu_source_upload"], False)
        for field in ("read_start", "read_end", "readbacks"):
            self.assertEqual(producer[field], 2)
        self.assertEqual(producer["sync_error"], 0)
        self.assertIs(producer["released"], True)
        self.assertEqual(result["bytes_compared"], 3110400 + 8298496)
        self.assertEqual(producer["decoded_sha256"], self.contract["expected_buffers"]["decoded"]["sha256"])

    def test_two_pre_submit_stops_stay_failed_and_side_effect_free(self):
        for result, error, producer_stage in zip(self.results[:2], (-5, -95), (5, 6)):
            self.assertEqual(result["state"], 8)
            self.assertEqual(result["error"], error)
            self.assertEqual(result["producer_stage"], producer_stage)
            for field in ("submit_attempts", "prime_imports", "owned_allocations", "target_mappings", "bytes_compared"):
                self.assertEqual(result[field], 0)
            self.assertIs(result["producer"]["released"], True)
        self.assertEqual(self.results[0]["producer"]["message"], "Unsupported pixel format")
        self.assertIn("0:4:0:0", self.results[1]["producer"]["caps"])
        self.assertIs(self.results[1]["source"]["bt601_limited"], False)

    @unittest.skipUnless(FFMPEG and FFPROBE, "Host FFmpeg/ffprobe needed for optional software fixture oracle")
    def test_software_only_decode_and_forward_csc_ccw_oracle(self):
        fixture = ROOT / self.contract["fixture"]["path"]
        self.assertEqual(hashlib.sha256(fixture.read_bytes()).hexdigest(), self.contract["fixture"]["sha256"])
        # Fixed regular synthetic file, explicit SOFTWARE codec, no hardware input or acceleration.
        raw = subprocess.run([FFMPEG, "-nostdin", "-v", "error", "-filter_threads", "1",
                              "-threads", "1", "-hwaccel", "none", "-c:v", "h264", "-f", "h264",
                              "-protocol_whitelist", "file,pipe", "-i", str(fixture), "-frames:v", "1",
                              "-an", "-sn", "-dn", "-pix_fmt", "nv12", "-c:v", "rawvideo", "-threads", "1",
                              "-f", "rawvideo", "pipe:1"], check=True, capture_output=True, timeout=30).stdout
        expected = self.contract["expected_buffers"]
        self.assertEqual(len(raw), expected["decoded"]["bytes"])
        self.assertEqual(hashlib.sha256(raw).hexdigest(), expected["decoded"]["sha256"])
        self.assertEqual(zlib.crc32(raw), expected["decoded"]["crc32"])
        target = bytearray([0xA5]) * 8298496
        for y in range(1920):
            for x in range(1080):
                uv = 1080 * 1920 + (y // 2) * 1080 + 2 * (x // 2)
                pixel = measured_601_bgra(raw[y * 1080 + x], raw[uv], raw[uv + 1])
                offset = 64 + (1079 - x) * 7680 + y * 4
                target[offset:offset + 4] = bytes(pixel)
        self.assertEqual(hashlib.sha256(target).hexdigest(), expected["target"]["sha256"])
        self.assertEqual(zlib.crc32(target), expected["target"]["crc32"])
        probe = subprocess.run([FFPROBE, "-v", "error", "-f", "h264", "-protocol_whitelist", "file,pipe",
                                "-show_streams", "-of", "json", str(fixture)], check=True,
                               capture_output=True, text=True, timeout=30)
        stream = json.loads(probe.stdout)["streams"][0]
        self.assertEqual((stream["width"], stream["height"]), (1080, 1920))
        for field in ("color_primaries", "color_transfer", "color_space"):
            self.assertEqual(stream[field], "smpte170m")
        self.assertEqual(stream["color_range"], "tv")

    def test_precise_paused_scope_and_clarified_timing_definitions(self):
        self.assertTrue(self.evidence["one_paused_g1_idr_import_csc_ccw_qualified"])
        self.assertFalse(self.evidence["generic_decoded_streaming_import_qualified"])
        self.assertNotIn("decoded_frame_import_qualified", self.evidence)
        self.assertFalse(self.evidence["fps60_qualified"])
        self.assertFalse(self.evidence["scanout_qualified"])
        self.assertFalse(self.contract["timing_measured"])
        self.assertEqual(self.results[-1]["decoded_source_scope"], "one-paused-G1-IDR-dmabuf")
        definitions = self.evidence["panel_joint_timing_captures"][0]["completion_interval_definitions"]
        self.assertEqual(definitions["all_16_recorded_gaps"]["sum_ns"], 92511827)
        self.assertEqual(definitions["15_measured_to_measured_gaps"]["sum_ns"], 85573856)


if __name__ == "__main__":
    unittest.main()
