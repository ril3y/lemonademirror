#!/usr/bin/env python3
"""Inspect regular files in a staged arm64 image. Never run target code or a GPU."""
import argparse
import configparser
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import stat
import struct
import sys

GPU_FILES = (
    "usr/bin/weston",
    "usr/lib/aarch64-linux-gnu/libweston-14/drm-backend.so",
    "usr/lib/aarch64-linux-gnu/libweston-14/gl-renderer.so",
    "usr/lib/aarch64-linux-gnu/weston/kiosk-shell.so",
    "usr/lib/aarch64-linux-gnu/libEGL.so.1",
    "usr/lib/aarch64-linux-gnu/libEGL_mesa.so.0",
    "usr/lib/aarch64-linux-gnu/libgbm.so.1",
    "usr/lib/aarch64-linux-gnu/libGLESv2.so.2",
    "usr/lib/aarch64-linux-gnu/libdrm_etnaviv.so.1",
    "usr/lib/aarch64-linux-gnu/dri/etnaviv_dri.so",
    "usr/lib/aarch64-linux-gnu/dri/mxsfb-drm_dri.so",
)
AUDIO_MODULES = (
    "kernel/sound/soc/codecs/snd-soc-tas5805m.ko",
    "kernel/sound/soc/codecs/snd-soc-dmic.ko",
    "kernel/sound/soc/fsl/snd-soc-imx-card.ko",
    "kernel/sound/soc/fsl/snd-soc-fsl-sai.ko",
    "kernel/drivers/dma/imx-sdma.ko",
)
NO_GENERIC_FIRMWARE = (
    "lib/firmware/tas5805m_dsp_tweeters.bin", "lib/firmware/tas5805m_dsp_woofers.bin",
    "lib/firmware/brcm/brcmfmac43455-sdio.bin", "lib/firmware/brcm/brcmfmac43455-sdio.clm_blob",
    "lib/firmware/brcm/brcmfmac43455-sdio.txt",
    "lib/firmware/brcm/brcmfmac43455-sdio.lululemon,mirror-v1.1.txt",
    "lib/firmware/brcm/BCM4345C0.hcd",
)
RUNTIME_FILES = (
    "etc/xdg/weston/weston.ini", "etc/systemd/system/lumenos-compositor.service",
    "usr/local/sbin/mirror-compositor",
    "etc/systemd/system/lumenos-lightsensor.service", "etc/systemd/system/lumenos-motion.service",
    "usr/local/sbin/lumenos-lightsensor", "usr/local/sbin/lumenos-motion",
    "etc/tmpfiles.d/lumenos-sensors.conf",
)


def image_path(root, name):
    """Resolve symlinks using IMAGE-root semantics, including absolute links."""
    root = Path(root).resolve(strict=True)
    pending = list(PurePosixPath(name).parts)
    if not pending or pending[0] == "/":
        raise ValueError(f"expected image-relative path: {name}")
    done, links = [], 0
    while pending:
        part = pending.pop(0)
        if part in ("", "."):
            continue
        if part == "..":
            if not done:
                raise ValueError(f"image path escapes root: {name}")
            done.pop()
            continue
        current = root.joinpath(*done, part)
        mode = current.lstat().st_mode
        if stat.S_ISLNK(mode):
            links += 1
            if links > 40:
                raise ValueError(f"symlink loop: {name}")
            target = PurePosixPath(os.readlink(current))
            if target.is_absolute():
                done = []
                target = PurePosixPath(*target.parts[1:])
            pending = list(target.parts) + pending
        else:
            done.append(part)
    return root.joinpath(*done)


def digest(path):
    with open(path, "rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def file_record(root, name, elf=False):
    path = image_path(root, name)
    if not stat.S_ISREG(path.stat().st_mode) or path.stat().st_size == 0:
        raise ValueError(f"missing/empty regular image component: {name}")
    if elf:
        with path.open("rb") as stream:
            header = stream.read(20)
        if len(header) != 20 or header[:6] != b"\x7fELF\x02\x01" or struct.unpack_from("<H", header, 18)[0] != 183:
            raise ValueError(f"component is not little-endian ELF64 AArch64: {name}")
    return {"path": name, "resolved": str(path.relative_to(Path(root).resolve())),
            "bytes": path.stat().st_size, "sha256": digest(path)}


def inspect_root(root, kernel_release, package_manifest, image, dtb, owner=0):
    root = Path(root).resolve(strict=True)
    # Refuse known per-unit data in generic output. Test lexically too: dangling
    # links at these paths are not acceptable substitutes for absent firmware.
    for name in NO_GENERIC_FIRMWARE:
        parent, base = name.rsplit("/", 1)
        try:
            candidate = image_path(root, parent) / base
            if os.path.lexists(candidate):
                raise ValueError(f"per-unit firmware in generic image: {name}")
        except FileNotFoundError:
            pass
    for pattern in ("etc/ssh/ssh_host_*", "etc/NetworkManager/system-connections/*",
                    "var/lib/mirror-firstboot/critical.done", "var/lib/mirror-firstboot/reboot.requested",
                    "etc/lumenos/sensors/enable-*-prototype"):
        if list(root.glob(pattern)):
            raise ValueError(f"credentials/provisioned state in generic image: {pattern}")
    packages = json.loads(Path(package_manifest).read_text())
    if packages.get("target_architecture") != "arm64" or not packages.get("packages"):
        raise ValueError("missing arm64 installed-package evidence")
    files = [file_record(root, name, elf=True) for name in GPU_FILES]
    module_base = f"lib/modules/{kernel_release}/"
    deps = {}
    for line in image_path(root, module_base + "modules.dep").read_text().splitlines():
        name, values = line.split(":", 1)
        deps[name] = values.split()
    visited = set()

    def module(name):
        if name in visited:
            return
        if name not in deps or PurePosixPath(name).is_absolute() or ".." in PurePosixPath(name).parts:
            raise ValueError(f"missing/invalid module dependency: {name}")
        visited.add(name)
        files.append(file_record(root, module_base + name, elf=True))
        for dependency in deps[name]:
            module(dependency)
    for name in AUDIO_MODULES:
        module(name)
    for name in ("etc/asound.conf", "var/lib/alsa/asound.state", "usr/local/sbin/mirror-firstboot"):
        files.append(file_record(root, name))
    files.extend(file_record(root, name) for name in RUNTIME_FILES)
    for name in RUNTIME_FILES:
        path = image_path(root, name)
        while True:
            info = path.stat()
            if info.st_uid != owner or stat.S_IMODE(info.st_mode) & 0o022:
                raise ValueError(f"runtime path must be root-owned/non-writable by others: {name}")
            if path == root:
                break
            path = path.parent
    config = configparser.ConfigParser(interpolation=None)
    config.read_string(image_path(root, RUNTIME_FILES[0]).read_text())
    for section, key, value in (("core", "backend", "drm"), ("core", "renderer", "gl"),
                                ("core", "shell", "kiosk"), ("core", "xwayland", "false"),
                                ("output", "name", "LVDS-1"), ("output", "transform", "rotate-90"),
                                ("output", "mode", "current"), ("output", "scale", "1")):
        if config.get(section, key, fallback=None) != value:
            raise ValueError(f"Weston profile mismatch: {section}.{key}")
    dtb = Path(dtb)
    with dtb.open("rb") as stream:
        header = stream.read(8)
    if len(header) != 8 or header[:4] != bytes.fromhex("d00dfeed") or struct.unpack_from(">I", header, 4)[0] != dtb.stat().st_size:
        raise ValueError("DTB header/length mismatch")
    return {"schema_version": 1, "scope": "offline staged files; runtime GPU/audio untested",
            "kernel_release": kernel_release, "packages": packages["packages"], "files": files,
            "boot_components": [{"name": p.name, "bytes": p.stat().st_size, "sha256": digest(p)}
                                for p in (Path(image), dtb)]}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest="mode", required=True)
    root = modes.add_parser("root")
    for name in ("root", "kernel-release", "packages", "image", "dtb", "manifest"):
        root.add_argument("--" + name, required=True)
    artifacts = modes.add_parser("artifacts")
    artifacts.add_argument("--directory", required=True)
    args = parser.parse_args(argv)
    try:
        if args.mode == "root":
            data = inspect_root(args.root, args.kernel_release, args.packages, args.image, args.dtb)
            Path(args.manifest).write_text(json.dumps(data, indent=2, sort_keys=True) + "\n")
        else:
            directory = Path(args.directory)
            names = ["mirror-rootfs.img.xz", "mirror-boot.img", "build-components.json", "image-gpu-packages.json"]
            names.extend(n for n in ("userspace-inputs.json", "installed-packages.tsv",
                                      "kernel-build.json", "kernel-checks.json") if (directory / n).is_file())
            data = {"schema_version": 1, "scope": "generic input artifacts, not personalized boot or per-unit firmware",
                    "artifacts": [{"name": n, "bytes": (directory / n).stat().st_size,
                                   "sha256": digest(directory / n)} for n in names]}
            (directory / "artifact-manifest.json").write_text(json.dumps(data, indent=2, sort_keys=True) + "\n")
    except (OSError, ValueError, KeyError, struct.error, configparser.Error) as error:
        print(f"image profile FAILED: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
