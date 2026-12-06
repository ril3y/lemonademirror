"""Rooted file inspection tests: regular fixtures only, no chroot/GPU/mounts."""
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest

REPO = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("image_profile", REPO / "image/check-image-profile.py")
PROFILE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PROFILE)
ELF = b"\x7fELF\x02\x01" + bytes(12) + struct.pack("<H", 183)


class ImageProfile(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def put(self, name, data=b"fixture"):
        p = self.root / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
        p.chmod(0o644)
        parent = p.parent
        while parent != self.root:
            parent.chmod(0o755)
            parent = parent.parent
        return p

    def test_absolute_symlink_uses_image_root(self):
        self.put("usr/lib/real", ELF)
        (self.root / "alias").symlink_to("/usr/lib/real")
        self.assertEqual(PROFILE.file_record(self.root, "alias", True)["resolved"], "usr/lib/real")

    def test_symlink_escape_loop_and_wrong_arch_refuse(self):
        (self.root / "escape").symlink_to("../outside")
        (self.root / "loop").symlink_to("loop")
        for name in ("escape", "loop"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                PROFILE.image_path(self.root, name)
        self.put("x86", ELF[:18] + struct.pack("<H", 62))
        with self.assertRaisesRegex(ValueError, "AArch64"):
            PROFILE.file_record(self.root, "x86", True)

    def complete(self):
        for name in PROFILE.GPU_FILES:
            self.put(name, ELF)
        for name in PROFILE.AUDIO_MODULES:
            self.put("lib/modules/test/" + name, ELF)
        self.put("lib/modules/test/modules.dep", "".join(n + ":\n" for n in PROFILE.AUDIO_MODULES).encode())
        for name in ("etc/asound.conf", "var/lib/alsa/asound.state", "usr/local/sbin/mirror-firstboot"):
            self.put(name)
        for name in PROFILE.RUNTIME_FILES:
            self.put(name, (REPO / "rootfs/overlay" / name).read_bytes())
        self.put("packages.json", json.dumps({"target_architecture": "arm64", "packages": [{"package": "weston"}]}).encode())
        self.put("Image", b"kernel")
        self.put("dtb", bytes.fromhex("d00dfeed") + struct.pack(">I", 8))

    def inspect(self):
        import os
        return PROFILE.inspect_root(self.root, "test", self.root / "packages.json", self.root / "Image", self.root / "dtb", owner=os.geteuid())

    def test_privileged_helper_must_not_be_group_writable(self):
        self.complete()
        helper = self.root / "usr/local/sbin/mirror-compositor"
        helper.chmod(0o775)
        with self.assertRaisesRegex(ValueError, "non-writable"):
            self.inspect()

    def test_complete_fixture_and_missing_transitive_module(self):
        self.complete()
        self.assertEqual(self.inspect()["kernel_release"], "test")
        self.put("lib/modules/test/modules.dep", (PROFILE.AUDIO_MODULES[0] + ": missing.ko\n").encode())
        with self.assertRaisesRegex(ValueError, "missing.ko"):
            self.inspect()

    def test_generic_vendor_payload_or_secret_refused(self):
        self.complete()
        for name in (PROFILE.NO_GENERIC_FIRMWARE[0], "etc/ssh/ssh_host_ed25519_key",
                     "etc/lumenos/sensors/enable-als-windows-prototype",
                     "etc/lumenos/sensors/enable-motion-prototype"):
            p = self.put(name)
            with self.subTest(name=name), self.assertRaises(ValueError):
                self.inspect()
            p.unlink()

    def test_missing_gpu_component_and_invalid_dtb_refuse(self):
        self.complete()
        self.put("dtb", b"bad")
        with self.assertRaisesRegex(ValueError, "DTB"):
            self.inspect()
        (self.root / PROFILE.GPU_FILES[1]).unlink()
        with self.assertRaises(FileNotFoundError):
            self.inspect()


if __name__ == "__main__":
    unittest.main()
