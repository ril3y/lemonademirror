# SPDX-License-Identifier: MIT
"""Replay one fixed saved owned-AR24 rotation. No device/driver execution."""
import hashlib
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parent


class OwnedRotationCapture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (ROOT / "owned-rotation-capture.json").read_bytes()
        cls.capture = json.loads(cls.raw)
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())
        cls.record = cls.evidence["owned_rotation_captures"][0]
        cls.source = bytes.fromhex(cls.capture["actual_source_hex"])
        cls.target = bytes.fromhex(cls.capture["actual_target_hex"])

    def forward_rotation(self, clockwise):
        # Independent forward pixel placement, not the transport's encoder.
        output = bytearray([0xA5] * 4096)
        for y in range(16):
            for x in range(8):
                dx, dy = (15 - y, x) if clockwise else (y, 7 - x)
                src = 64 + y * 32 + x * 4
                dst = 64 + dy * 64 + dx * 4
                output[dst:dst + 4] = self.source[src:src + 4]
        return bytes(output)

    def test_capture_identity_and_known_completion(self):
        self.assertEqual(hashlib.sha256(self.raw).hexdigest(), self.record["capture_sha256"])
        for key, value in {"case": 262145, "state": 7, "error": 0, "cleanup_error": 0,
                           "fence_status": 1, "readback_fini_error": 0, "bytes_compared": 8192}.items():
            self.assertEqual(self.capture[key], value)
        self.assertIs(self.capture["pixel_match"], True)
        self.assertIs(self.capture["fence_checked"], True)
        self.assertEqual(self.capture["features"], self.evidence["hardware_profile"]["features"])

    def test_ccw_independent_forward_pixels_and_all_guards(self):
        self.assertEqual(self.forward_rotation(False), self.target)
        for role, data in [("source", self.source), ("target", self.target)]:
            self.assertEqual(len(data), 4096)
            self.assertEqual(hashlib.sha256(data).hexdigest(), self.record["buffers"][role]["sha256"])
        self.assertEqual(self.source[:64], bytes([0x5A]) * 64)
        self.assertEqual(self.source[576:], bytes([0x5A]) * (4096 - 576))
        self.assertEqual(self.target[:64], bytes([0xA5]) * 64)
        self.assertEqual(self.target[576:], bytes([0xA5]) * (4096 - 576))

    def test_cw_is_a_distinct_rejected_prediction(self):
        clockwise = self.forward_rotation(True)
        self.assertEqual(hashlib.sha256(clockwise).hexdigest(), self.record["buffers"]["clockwise_alternative"]["sha256"])
        self.assertEqual(sum(a != b for a, b in zip(clockwise, self.target)), 378)
        pixels = {self.source[64 + n * 4:68 + n * 4] for n in range(128)}
        self.assertEqual(len(pixels), 128)

    def test_fixed_scope_does_not_promote_renderer_or_generic_rotation(self):
        self.assertEqual(self.record["geometry"]["source_physical"], [8, 16])
        self.assertEqual(self.record["geometry"]["target_physical"], [16, 8])
        self.assertEqual(self.record["geometry"]["source_pitch"], 32)
        self.assertEqual(self.record["geometry"]["target_pitch"], 64)
        self.assertEqual(self.record["geometry"]["source_angle_field"], 4)
        self.assertTrue(self.evidence["owned_ar24_8x16_ccw_copy_qualified"])
        self.assertFalse(self.evidence["generic_rotation_qualified"])
        self.assertFalse(self.evidence["generic_decoded_streaming_import_qualified"])
        self.assertFalse(self.evidence["fps60_qualified"])
        self.assertIs(self.capture["scanout"], False)
        self.assertIs(self.capture["gpu_qualified"], False)


if __name__ == "__main__":
    unittest.main()
