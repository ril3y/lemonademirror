# SPDX-License-Identifier: MIT
"""Saved streaming-result and expected-vector checks, not raw GPU-byte replay."""
import hashlib
import json
from pathlib import Path
import unittest
import zlib

ROOT = Path(__file__).resolve().parent


def expected_buffers():
    """CPU-only forward CCW fixture; contains no encoder, driver or GPU calls."""
    width, height, size = 1080, 1920, 8298496
    source = bytearray([0x5A]) * size
    for y in range(height):
        for x in range(width):
            offset = 64 + (y * width + x) * 4
            source[offset:offset + 4] = bytes((x & 255, y & 255, (x >> 8) | ((y >> 8) << 3), 255))
    for x, y, argb in [(0, 0, 0xFF0000FF), (1079, 0, 0xFF00FF00),
                       (0, 1919, 0xFFFF0000), (1079, 1919, 0xFFFFFF00)]:
        offset = 64 + (y * width + x) * 4
        source[offset:offset + 4] = argb.to_bytes(4, "little")
    target = bytearray([0xA5]) * size
    for y in range(height):
        for x in range(width):
            src = 64 + (y * width + x) * 4
            dst = 64 + ((width - 1 - x) * height + y) * 4
            target[dst:dst + 4] = source[src:src + 4]
    return source, target


class PanelRotationResult(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (ROOT / "panel-rotation-result.json").read_bytes()
        cls.capture = json.loads(cls.raw)
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())
        cls.record = cls.evidence["owned_panel_rotation_captures"][0]
        cls.expected = expected_buffers()

    def test_saved_result_identity_and_single_submission(self):
        self.assertEqual(hashlib.sha256(self.raw).hexdigest(), self.record["capture_sha256"])
        for field, value in {"case": 262146, "state": 7, "error": 0, "cleanup_error": 0,
                             "stage": 23, "fence_status": 1, "submit_attempts": 1,
                             "bands": 120, "packet_words": 1764}.items():
            self.assertEqual(self.capture[field], value)
        self.assertIs(self.capture["fence_checked"], True)
        self.assertIs(self.capture["pixel_match"], True)
        self.assertEqual(self.capture["features"], self.evidence["hardware_profile"]["features"])

    def test_report_requires_full_byte_comparisons_not_crc_alone(self):
        self.assertEqual(self.capture["bytes_compared"], 16596992)
        self.assertEqual([v["role"] for v in self.capture["views"]], ["target", "source"])
        for view in self.capture["views"]:
            self.assertEqual(view["bytes"], 8298496)
            self.assertIs(view["match"], True)
            self.assertEqual(view["mismatches"], 0)
            self.assertEqual(view["guard_mismatches"], 0)
            self.assertEqual(view["fini_error"], 0)
            self.assertEqual(view["samples"], [])
            self.assertEqual(view["crc32"], self.record["expected_buffers"][view["role"]]["crc32"])

    def test_regenerated_expected_full_buffers_and_guards(self):
        # These are EXPECTED bytes; the GPU's raw output was not retained.
        for role, data, guard in zip(("source", "target"), self.expected, (0x5A, 0xA5)):
            expected = self.record["expected_buffers"][role]
            self.assertEqual(len(data), expected["bytes"])
            self.assertEqual(hashlib.sha256(data).hexdigest(), expected["sha256"])
            self.assertEqual(zlib.crc32(data), expected["crc32"])
            self.assertEqual(data[:64], bytes([guard]) * 64)
            self.assertEqual(data[64 + 8294400:], bytes([guard]) * 4032)

    def test_no_raw_readback_timing_or_renderer_promotion(self):
        self.assertFalse(self.record["raw_actual_snapshots_available"])
        self.assertFalse(self.record["actual_buffer_sha256_retained"])
        self.assertFalse(self.record["gpu_timing_measured"])
        self.assertFalse(any(name.endswith("_hex") for name in self.capture))
        self.assertTrue(self.evidence["owned_ar24_1080x1920_ccw_copy_qualified"])
        self.assertFalse(self.evidence["generic_rotation_qualified"])
        self.assertFalse(self.evidence["generic_decoded_streaming_import_qualified"])
        self.assertFalse(self.evidence["scanout_qualified"])
        self.assertFalse(self.evidence["fps60_qualified"])
        self.assertIs(self.capture["gpu_qualified"], False)


if __name__ == "__main__":
    unittest.main()
