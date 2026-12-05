#!/usr/bin/env python3
"""
install-amp-firmware.py - per-unit TAS5805M amp DSP firmware composer (host side).

LumenOS speakers are a 2-way active system driven by two TAS5805M amps (tweeters
and woofers). The mainline snd_soc_tas5805m driver will not probe without a
per-amp DSP config file in /lib/firmware (tas5805m_dsp_<name>.bin); the DSP
tables ARE the crossover that keeps bass out of the tweeters, so they are
required for sound and for tweeter safety.

Those tables live inside this board's own stock Android kernel (boot_a). This
tool reads THIS unit's boot_a from the freshly-flashed eMMC (or a boot_a image),
runs the reviewed offline extractor (extract-amp-profile.py) to regenerate the
unit's role-bound tables, verifies them, and installs them into the rootfs we
just wrote (userdata / #9) at /lib/firmware.

Why host-side and per-unit (NOT a committed blob):
  * The tables are proprietary vendor firmware. They are never redistributed:
    they are derived from the unit's own partition and installed only onto that
    same unit - exactly how firstboot handles this board's Wi-Fi firmware.
  * Per-unit extraction means every Mirror "just works" from its own vendor data
    with nothing vendor-derived checked into the repo or shipped in the image.

Fail-closed: if the extractor cannot produce verified tables, the rootfs is left
UNTOUCHED and the tool exits non-zero. The unit then boots without amp firmware
(audio inactive) - it is never bricked, and this tool can be re-run.

Run as root AFTER flash-mirror.py, against the same exposed eMMC. Example:
    sudo ./install-amp-firmware.py /dev/sdX

The GPT reader below is copied verbatim from image/flash-mirror.py (source of
truth); keep the two in sync if the partition format ever changes.
"""

import argparse
import binascii
import hashlib
import os
import struct
import subprocess
import sys
import tempfile
import uuid

SECTOR = 512
CHUNK = 8 << 20

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
DEFAULT_PROFILE = os.path.join(HERE, "..", "..", "profiles", "mirror-v1.1-tas5806.json")
DEFAULT_EXTRACTOR = os.path.join(HERE, "extract-amp-profile.py")

# The two files the tas5805m driver requests (DT ti,dsp-config-name = woofers/tweeters).
TABLES = ("tas5805m_dsp_woofers.bin", "tas5805m_dsp_tweeters.bin")


def die(msg):
    sys.stderr.write("ERROR: %s\n" % msg)
    sys.exit(2)


def note(msg):
    print(msg, flush=True)


# --------------------------------------------------- GPT (copied from flash-mirror.py)
def read_gpt(disk):
    disk.seek(SECTOR)
    header = disk.read(SECTOR)
    if header[:8] != b"EFI PART":
        die("no GPT on this disk, so it isn't an exposed Mirror eMMC")
    hsize = struct.unpack_from("<I", header, 12)[0]
    check = bytearray(header[:hsize])
    check[16:20] = b"\0\0\0\0"
    if binascii.crc32(bytes(check)) != struct.unpack_from("<I", header, 16)[0]:
        die("the GPT header checksum is wrong")
    lba, count, size = struct.unpack_from("<QII", header, 72)
    disk.seek(lba * SECTOR)
    table = disk.read(count * size)
    if binascii.crc32(table) != struct.unpack_from("<I", header, 88)[0]:
        die("the GPT table checksum is wrong")
    parts = {}
    for i in range(count):
        entry = table[i * size:(i + 1) * size]
        if entry[:16] == b"\0" * 16:
            continue
        first, last = struct.unpack_from("<QQ", entry, 32)
        name = entry[56:128].decode("utf-16-le").split("\0")[0]
        parts[name] = (first, last - first + 1, str(uuid.UUID(bytes_le=entry[16:32])))
    return parts


# --------------------------------------------------------------------- helpers
def read_region(device, offset, length, out_path):
    """Copy [offset, offset+length) of the raw device into out_path."""
    with open(device, "rb") as src, open(out_path, "wb") as dst:
        src.seek(offset)
        left = length
        while left:
            chunk = src.read(min(CHUNK, left))
            if not chunk:
                die("boot_a ended early while reading it from the device")
            dst.write(chunk)
            left -= len(chunk)


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(CHUNK), b""):
            h.update(chunk)
    return h.hexdigest()


def run_extractor(extractor, boot_a, profile, out_dir):
    """Run the reviewed offline extractor. Returns dir holding the tables, or None
    (fail-closed: extractor refused / produced an audio-unavailable marker)."""
    cmd = [sys.executable, extractor,
           "--boot-a", boot_a, "--profile", profile,
           "--out-dir", out_dir, "--capture-id", "install"]
    note(">>> extracting this unit's amp tables from boot_a ...")
    proc = subprocess.run(cmd, capture_output=True, text=True)
    sys.stdout.write(proc.stdout)
    if proc.returncode != 0:
        sys.stderr.write(proc.stderr)
        note(">>> extractor declined to produce tables (fail-closed).")
        return None
    gen = os.path.join(out_dir, "current")
    if not os.path.isdir(gen):
        # some builds publish into out_dir/gen-*; fall back to newest gen dir
        gens = [os.path.join(out_dir, d) for d in os.listdir(out_dir)
                if d.startswith("gen-") and os.path.isdir(os.path.join(out_dir, d))]
        if not gens:
            note(">>> extractor wrote no generation directory (fail-closed).")
            return None
        gen = max(gens, key=os.path.getmtime)
    for t in TABLES:
        if not os.path.isfile(os.path.join(gen, t)):
            note(">>> extractor did not emit %s - audio unavailable (fail-closed)." % t)
            return None
    return gen


def mount_rootfs(device, offset, length, mnt):
    subprocess.run(
        ["mount", "-o", "rw,offset=%d,sizelimit=%d" % (offset, length), device, mnt],
        check=True)


def umount_rootfs(mnt):
    subprocess.run(["sync"], check=False)
    subprocess.run(["umount", mnt], check=True)


# ------------------------------------------------------------------------ main
def main():
    ap = argparse.ArgumentParser(description="Install this unit's TAS5805M amp DSP firmware into the flashed rootfs.")
    ap.add_argument("device", help="the exposed Mirror eMMC, e.g. /dev/sdX (same one flash-mirror.py wrote)")
    ap.add_argument("--profile", default=os.path.abspath(DEFAULT_PROFILE))
    ap.add_argument("--extractor", default=DEFAULT_EXTRACTOR)
    ap.add_argument("--boot-partition", default="boot_a", help="GPT name of the stock kernel partition")
    ap.add_argument("--rootfs-partition", default="userdata", help="GPT name of the LumenOS rootfs partition")
    ap.add_argument("--firmware-dir", default="lib/firmware", help="path inside the rootfs for the tables")
    ap.add_argument("--dry-run", action="store_true", help="extract + verify, but do not mount or write the rootfs")
    args = ap.parse_args()

    if not args.dry_run and os.geteuid() != 0:
        die("mounting the rootfs needs root; run with sudo (or use --dry-run)")
    for p in (args.profile, args.extractor):
        if not os.path.isfile(p):
            die("missing required file: %s" % p)

    with open(args.device, "rb") as disk:
        parts = read_gpt(disk)
    if args.boot_partition not in parts:
        die("no %s partition on this disk" % args.boot_partition)
    if args.rootfs_partition not in parts:
        die("no %s partition on this disk" % args.rootfs_partition)
    b_first, b_count, _ = parts[args.boot_partition]
    r_first, r_count, _ = parts[args.rootfs_partition]
    boot_off, boot_len = b_first * SECTOR, b_count * SECTOR
    root_off, root_len = r_first * SECTOR, r_count * SECTOR

    work = tempfile.mkdtemp(prefix="amp-install-")
    boot_a = os.path.join(work, "boot_a.img")
    out_dir = os.path.join(work, "tables")  # extractor creates this itself

    note(">>> reading %s (%d MiB) from %s ..." % (args.boot_partition, boot_len >> 20, args.device))
    read_region(args.device, boot_off, boot_len, boot_a)
    if open(boot_a, "rb").read(8) != b"ANDROID!":
        die("%s is not an Android boot image - wrong disk or damaged partition" % args.boot_partition)

    gen = run_extractor(args.extractor, boot_a, args.profile, out_dir)
    if gen is None:
        note("============================================================")
        note(" AUDIO UNAVAILABLE - no verified amp tables for this unit.")
        note(" The rootfs was NOT modified; the unit will boot without amp")
        note(" firmware (no sound). Safe to re-run this tool.")
        note("============================================================")
        sys.exit(1)

    note(">>> verified tables:")
    for t in TABLES:
        note("    %s  %s" % (sha256_file(os.path.join(gen, t)), t))

    if args.dry_run:
        note(">>> --dry-run: tables are in %s ; rootfs left untouched." % gen)
        return

    mnt = os.path.join(work, "root")
    os.mkdir(mnt)
    note(">>> mounting %s (rootfs) and installing tables ..." % args.rootfs_partition)
    mount_rootfs(args.device, root_off, root_len, mnt)
    try:
        fwdir = os.path.join(mnt, args.firmware_dir)
        os.makedirs(fwdir, exist_ok=True)
        for t in TABLES:
            src, dst = os.path.join(gen, t), os.path.join(fwdir, t)
            with open(src, "rb") as s, open(dst, "wb") as d:
                d.write(s.read())
            os.chmod(dst, 0o644)
            os.chown(dst, 0, 0)
            if sha256_file(src) != sha256_file(dst):
                die("installed %s does not match the extracted table - do not reboot; re-run this tool" % t)
    finally:
        umount_rootfs(mnt)

    note("============================================================")
    note(" SUCCESS - this unit's amp DSP tables are installed in the")
    note(" rootfs at /%s. On next boot the tas5805m driver will find" % args.firmware_dir)
    note(" them and the speakers come up. Nothing was redistributed.")
    note("============================================================")


if __name__ == "__main__":
    main()
