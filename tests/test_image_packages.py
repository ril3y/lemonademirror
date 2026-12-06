"""Offline package-selection and installed-target negative cases; no apt/chroot."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("image_packages", ROOT / "image/check-image-packages.py")
CHECK = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(CHECK)


class ImagePackageChecks(unittest.TestCase):
    def test_required_not_in_reference_is_still_selected(self):
        self.assertEqual(CHECK.select_packages(["old-reference"], ["weston"], ["weston"]),
                         ["weston"])

    def test_missing_required_never_silently_intersected(self):
        with self.assertRaisesRegex(ValueError, "libgles2, weston"):
            CHECK.select_packages(["alsa-utils"], ["weston", "libgles2"], ["alsa-utils"])

    def test_selection_is_deterministic_and_unique(self):
        self.assertEqual(CHECK.select_packages(["weston", "alsa-utils", "weston"],
                                               ["weston"], ["weston", "alsa-utils"]),
                         ["alsa-utils", "weston"])

    def test_installed_arch_qualified_name_and_version(self):
        result = CHECK.installed_packages(["weston"], "weston:arm64\tii \t14.0.2-1\tarm64\n", "arm64")
        self.assertEqual(result[0]["version"], "14.0.2-1")

    def test_wrong_arch_and_unconfigured_package_refused(self):
        for row in ("weston\tii \t14\tamd64\n", "weston\tiU \t14\tarm64\n"):
            with self.subTest(row=row), self.assertRaises(ValueError):
                CHECK.installed_packages(["weston"], row, "arm64")

    def test_missing_duplicate_and_malformed_records_refused(self):
        row = "weston\tii \t14\tarm64\n"
        for text in ("", row + row, "weston ii 14 arm64"):
            with self.subTest(text=text), self.assertRaises(ValueError):
                CHECK.installed_packages(["weston"], text, "arm64")

    def test_package_name_cannot_be_option_or_shell_text(self):
        with tempfile.TemporaryDirectory() as directory:
            p = Path(directory) / "packages.txt"
            for invalid in ("--allow-unauthenticated", "weston; echo bad", "weston another"):
                p.write_text(invalid + "\n")
                with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                    CHECK.names(p)

    def test_real_gpu_manifest_has_exact_requested_set(self):
        expected = {"weston", "libweston-14-0", "libegl1", "libegl-mesa0", "libgbm1",
                    "libgles2", "libgl1-mesa-dri", "mesa-libgallium", "libdrm2",
                    "libdrm-etnaviv1", "libpam-systemd"}
        self.assertEqual(set(CHECK.names(ROOT / "image/required-gpu-packages.txt")), expected)


if __name__ == "__main__":
    unittest.main()
