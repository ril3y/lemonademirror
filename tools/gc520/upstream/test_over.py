# SPDX-License-Identifier: MIT
"""Portable saved-vector tests only. Never opens DRM or executes target code."""
import hashlib
import json
from pathlib import Path
import unittest

from over import over_bgra

ROOT = Path(__file__).resolve().parent


class MeasuredOver(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.vectors = json.loads((ROOT / "over-vectors.json").read_text())
        cls.evidence = json.loads((ROOT / "evidence.json").read_text())

    def test_every_saved_measured_pixel(self):
        self.assertEqual(len(self.vectors["pixels"]), 1536)
        for pixel in self.vectors["pixels"]:
            self.assertEqual(list(over_bgra(pixel["source"], pixel["destination"])), pixel["observed"])

    def test_complete_buffers_include_untouched_guards(self):
        for group, record in enumerate(self.evidence["over_captures"]):
            source = bytearray([0x5A] * 4096)
            destination = bytearray([0xA5] * 4096)
            modeled = bytearray(destination)
            observed = bytearray(destination)
            for n, pixel in enumerate(self.vectors["pixels"][group * 768:(group + 1) * 768]):
                offset = 64 + n * 4
                source[offset:offset + 4] = bytes(pixel["source"])
                destination[offset:offset + 4] = bytes(pixel["destination"])
                modeled[offset:offset + 4] = bytes(over_bgra(pixel["source"], pixel["destination"]))
                observed[offset:offset + 4] = bytes(pixel["observed"])
            for name, data in [("source", source), ("initial", destination), ("target", observed)]:
                self.assertEqual(hashlib.sha256(data).hexdigest(), record["buffers"][name]["sha256"])
            self.assertEqual(modeled, observed)

    def test_matrix_coverage_and_overlap(self):
        first = self.vectors["pixels"][:768]
        second = self.vectors["pixels"][768:]
        a = {(p["source"][3], p["destination"][3]) for p in first}
        b = {(p["source"][3], p["destination"][3]) for p in second}
        self.assertEqual(a, {(x, y) for x in range(256) for y in (86, 254, 255)})
        self.assertEqual(b, {(x, y) for x in (2, 64, 128) for y in range(256)})
        self.assertEqual(len(a & b), 9)
        self.assertEqual(len(a | b), 1527)

    def test_transparent_and_opaque_endpoints(self):
        for alpha in range(256):
            destination = (alpha, alpha // 2, 0, alpha)
            self.assertEqual(over_bgra((0, 0, 0, 0), destination), destination)
            self.assertEqual(over_bgra((127, 85, 63, 255), destination), (127, 85, 63, 255))

    def test_model_domain_all_alpha_pairs_not_silicon_claim(self):
        for sa in range(256):
            for da in range(256):
                result = over_bgra((sa, sa // 2, 0, sa), (da, da // 2, 0, da))
                self.assertTrue(all(0 <= c <= 255 for c in result))

    def test_rgb_above_alpha_is_prediction_only(self):
        self.assertEqual(over_bgra((2, 1, 0, 2), (128, 64, 0, 128)), (129, 64, 0, 128))
        self.assertFalse(any(max(p["observed"][:3]) > p["observed"][3] for p in self.vectors["pixels"]))

    def test_invalid_inputs_refuse(self):
        for pixel in [(0, 0, 0), (256, 0, 0, 255), (1, 0, 0, 0), (True, 0, 0, 255)]:
            with self.assertRaises(ValueError):
                over_bgra(pixel, (0, 0, 0, 0))

    def test_original_failed_oracle_record_is_preserved(self):
        for capture in self.evidence["over_captures"]:
            self.assertEqual(capture["recorded_old_oracle_state"], {"state": 8, "error": -74, "pixel_match": False})
        self.assertFalse(self.evidence["scanout_qualified"])
        self.assertFalse(self.evidence["fps60_qualified"])


if __name__ == "__main__":
    unittest.main()
