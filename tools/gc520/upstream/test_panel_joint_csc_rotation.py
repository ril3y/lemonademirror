# SPDX-License-Identifier: MIT
"""Saved full-size joint result + expected vectors, not raw GPU-byte replay."""
import hashlib
import json
from pathlib import Path
import unittest
import zlib

from csc import measured_601_bgra

ROOT = Path(__file__).resolve().parent


def expected_buffers():
    """CPU-only source fixture and forward CSC/CCW reconstruction."""
    width, height, pitch, size = 1080, 1920, 1088, 8298496
    y_base, uv_base = 256, 2093056
    source = bytearray([0x5A]) * size
    for y in range(height):
        for x in range(width):
            source[y_base + y * pitch + x] = (13 * x + 7 * y + 17 * (x >> 3) + 19 * (y >> 2)) & 255
    for cy in range(height // 2):
        for cx in range(width // 2):
            offset = uv_base + cy * pitch + cx * 2
            source[offset] = (29 * cx + 17 * cy + 3 * (cx >> 4) + 11) & 255
            source[offset + 1] = (11 * cx + 31 * cy + 5 * (cy >> 4) + 23) & 255
    for cx, cy, values in [(0, 0, (81, 90, 240)), (539, 0, (145, 54, 34)),
                           (0, 959, (41, 240, 110)), (539, 959, (210, 16, 146))]:
        yy, u, v = values
        for dy in range(2):
            for dx in range(2):
                source[y_base + (cy * 2 + dy) * pitch + cx * 2 + dx] = yy
        offset = uv_base + cy * pitch + cx * 2
        source[offset:offset + 2] = bytes((u, v))
    target = bytearray([0xA5]) * size
    for y in range(height):
        for x in range(width):
            uv = uv_base + (y // 2) * pitch + 2 * (x // 2)
            pixel = measured_601_bgra(source[y_base + y * pitch + x], source[uv], source[uv + 1])
            offset = 64 + (width - 1 - x) * 7680 + y * 4
            target[offset:offset + 4] = bytes(pixel)
    return source, target


class PanelJointCscRotationResult(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (ROOT / "panel-joint-csc-rotation-result.json").read_bytes()
        cls.capture = json.loads(cls.raw)
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())
        cls.record = cls.evidence["panel_joint_csc_rotation_captures"][0]
        cls.expected = expected_buffers()

    def test_result_identity_complete_comparison_and_one_submit(self):
        self.assertEqual(hashlib.sha256(self.raw).hexdigest(), self.record["capture_sha256"])
        for key, value in {"case": 393218, "state": 7, "error": 0, "cleanup_error": 0,
                           "stage": 23, "fence_status": 1, "submit_attempts": 1,
                           "bands": 120, "packet_words": 1774, "bytes_compared": 16596992}.items():
            self.assertEqual(self.capture[key], value)
        self.assertIs(self.capture["pixel_match"], True)
        self.assertIs(self.capture["fence_checked"], True)
        self.assertEqual(self.capture["features"], self.evidence["hardware_profile"]["features"])
        self.assertEqual([view["role"] for view in self.capture["views"]], ["target", "source"])
        for view in self.capture["views"]:
            self.assertEqual(view["bytes"], 8298496)
            self.assertIs(view["match"], True)
            self.assertEqual(view["mismatches"], 0)
            self.assertEqual(view["guard_mismatches"], 0)
            self.assertEqual(view["fini_error"], 0)
            self.assertEqual(view["samples"], [])

    def test_expected_source_and_forward_csc_ccw_target_hashes(self):
        # Actual GPU snapshots were not retained: these are EXPECTED bytes only.
        for role, data in zip(("source", "target"), self.expected):
            record = self.record["expected_buffers"][role]
            self.assertEqual(len(data), record["bytes"])
            self.assertEqual(hashlib.sha256(data).hexdigest(), record["sha256"])
            self.assertEqual(zlib.crc32(data), record["crc32"])

    def test_physical_width_is_not_pitch_and_padding_stays_guarded(self):
        geometry = self.record["geometry"]
        self.assertEqual(geometry["source_visible_physical"], [1080, 1920])
        self.assertEqual(geometry["source_pitches"], [1088, 1088])
        self.assertTrue(geometry["source_width_is_NOT_padded_pitch"])
        self.assertEqual(geometry["UV_offset"], 2093056)
        self.assertEqual(geometry["source_active_bytes"], 3110400)
        self.assertEqual(geometry["source_guards_padding_tail_bytes"], 5188096)
        source, target = self.expected
        for base, rows in ((256, 1920), (2093056, 960)):
            for row in range(rows):
                self.assertEqual(source[base + row * 1088 + 1080:base + (row + 1) * 1088], b"\x5a" * 8)
        self.assertEqual(source[2089216:2093056], b"\x5a" * 3840)
        self.assertEqual(source[3137536:], b"\x5a" * (8298496 - 3137536))
        self.assertEqual(target[:64], b"\xa5" * 64)
        self.assertEqual(target[8294464:], b"\xa5" * 4032)

    def test_fixed_correctness_does_not_establish_internal_passes_or_timing(self):
        self.assertEqual(self.record["geometry"]["submit_count"], 1)
        self.assertIs(self.record["geometry"]["physical_internal_pass_count_proven"], False)
        self.assertTrue(self.record["geometry"]["allocation_compared_bytes_are_NOT_GPUtraffic"])
        self.assertFalse(self.record["timing_measured"])
        self.assertFalse(self.record["raw_actual_snapshots_available"])
        self.assertFalse(self.record["actual_buffer_sha256_retained"])
        self.assertTrue(self.evidence["owned_nv12_1080x1920_ccw_csc_qualified"])
        self.assertFalse(self.evidence["generic_joint_csc_rotation_qualified"])
        self.assertFalse(self.evidence["generic_decoded_streaming_import_qualified"])
        self.assertFalse(self.evidence["scanout_qualified"])
        self.assertFalse(self.evidence["fps60_qualified"])


if __name__ == "__main__":
    unittest.main()
