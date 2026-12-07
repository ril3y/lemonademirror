# SPDX-License-Identifier: MIT
"""Saved fixed joint NV12 CSC/CCW pixels; no renderer or device execution."""
import hashlib
import json
from pathlib import Path
import unittest

from csc import measured_601_bgra

ROOT = Path(__file__).resolve().parent


class JointCscRotationCapture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (ROOT / "joint-csc-rotation-capture.json").read_bytes()
        cls.capture = json.loads(cls.raw)
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())
        cls.record = cls.evidence["joint_csc_rotation_captures"][0]
        cls.source = bytes.fromhex(cls.capture["actual_source_hex"])
        cls.target = bytes.fromhex(cls.capture["actual_target_hex"])
        # A CPU construction, not a claim about the GPU's internal pass count.
        cls.converted = []
        for y in range(16):
            for x in range(32):
                uv = 2048 + (y // 2) * 64 + 2 * (x // 2)
                cls.converted.append(bytes(measured_601_bgra(
                    cls.source[256 + y * 64 + x], cls.source[uv], cls.source[uv + 1])))

    def rotated(self, clockwise):
        output = bytearray([0xA5]) * 4096
        for y in range(16):
            for x in range(32):
                dx, dy = (15 - y, x) if clockwise else (y, 31 - x)
                offset = 64 + dy * 64 + dx * 4
                output[offset:offset + 4] = self.converted[y * 32 + x]
        return output

    def test_saved_identity_and_known_completion(self):
        self.assertEqual(hashlib.sha256(self.raw).hexdigest(), self.record["capture_sha256"])
        for key, value in {"case": 393217, "state": 7, "error": 0, "cleanup_error": 0,
                           "fence_status": 1, "readback_fini_error": 0, "bytes_compared": 8192}.items():
            self.assertEqual(self.capture[key], value)
        self.assertIs(self.capture["pixel_match"], True)
        self.assertIs(self.capture["fence_checked"], True)
        self.assertEqual(self.capture["features"], self.evidence["hardware_profile"]["features"])

    def test_independent_csc_then_ccw_matches_all_bytes_and_guards(self):
        self.assertEqual(self.rotated(False), self.target)
        self.assertEqual(len(self.converted), 512)
        for role, data in (("source", self.source), ("target", self.target)):
            self.assertEqual(len(data), 4096)
            self.assertEqual(hashlib.sha256(data).hexdigest(), self.record["buffers"][role]["sha256"])
        self.assertEqual(self.target[:64], bytes([0xA5]) * 64)
        self.assertEqual(self.target[2112:], bytes([0xA5]) * (4096 - 2112))
        self.assertEqual(len({(y, 31 - x) for y in range(16) for x in range(32)}), 512)

    def test_wrong_direction_and_linear_order_are_distinct(self):
        clockwise = self.rotated(True)
        linear = bytearray([0xA5]) * 4096
        linear[64:2112] = b"".join(self.converted)
        self.assertEqual(sum(a != b for a, b in zip(clockwise, self.target)), 1390)
        self.assertEqual(sum(a != b for a, b in zip(linear, self.target)), 1402)
        self.assertEqual(hashlib.sha256(clockwise).hexdigest(), self.record["alternatives"]["opposite-CW"]["sha256"])
        self.assertEqual(hashlib.sha256(linear).hexdigest(), self.record["alternatives"]["unrotated-linear-order"]["sha256"])

    def test_one_commanded_draw_does_not_establish_internal_passes_or_fps(self):
        geometry = self.record["geometry"]
        self.assertEqual(geometry["source_physical"], [32, 16])
        self.assertEqual(geometry["target_physical"], [16, 32])
        self.assertEqual(geometry["UV_offset"], 2048)
        self.assertEqual(geometry["band_count"], 1)
        self.assertEqual(geometry["packet_words"], 104)
        self.assertEqual(geometry["draw_count"], 1)
        self.assertIs(geometry["physical_internal_pass_count_proven"], False)
        self.assertFalse(self.record["timing_measured"])
        self.assertTrue(self.evidence["owned_nv12_32x16_ccw_csc_qualified"])
        self.assertFalse(self.evidence["generic_joint_csc_rotation_qualified"])
        self.assertFalse(self.evidence["generic_decoded_streaming_import_qualified"])
        self.assertFalse(self.evidence["scanout_qualified"])
        self.assertFalse(self.evidence["fps60_qualified"])


if __name__ == "__main__":
    unittest.main()
