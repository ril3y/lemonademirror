#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Metadata-only Linux x86_64/aarch64 etnaviv query; NEVER submits a GPU job.

GET_PARAM returns cached identity in the reviewed Linux 6.18.60 driver.
No GEM allocation, mmap, SET_PARAM, submit, PM counter programming, or debugfs read.
Output is evidence to stdout. Run only on an explicitly selected etnaviv render node.
"""
import argparse
import errno
import fcntl
import json
import os
from pathlib import Path
import platform
import re
import stat
import struct

PARAM = struct.Struct("=IIQ")
GET_PARAM = (3 << 30) | (PARAM.size << 16) | (ord("d") << 8) | 0x40
assert PARAM.size == 16 and GET_PARAM == 0xC0106440


def query(fd, core, param):
    buf = bytearray(PARAM.pack(core, param, 0))
    fcntl.ioctl(fd, GET_PARAM, buf, True)
    return PARAM.unpack(buf)[2]


def collect(fd):
    cores = []
    for core in range(4):  # ETNA_MAX_PIPES in the reviewed UAPI
        try:
            model = query(fd, core, 1)
        except OSError as exc:
            if exc.errno == errno.ENXIO:
                continue
            raise
        item = {"core_index": core, "model": hex(model),
                "revision": hex(query(fd, core, 2)),
                "product_id": hex(query(fd, core, 0x1c)),
                "customer_id": hex(query(fd, core, 0x1d)),
                "eco_id": hex(query(fd, core, 0x1e))}
        words = [query(fd, core, p) for p in range(3, 16)]
        item["major_features"] = f"0x{words[0]:08x}"
        item["minor_features"] = [f"0x{x:08x}" for x in words[1:]]
        item["pipe_2d"] = bool(words[0] & 0x200)
        item["pipe_3d"] = bool(words[0] & 4)
        cores.append(item)
    if not cores:
        raise RuntimeError("no etnaviv cores returned")
    return cores


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("device", help="explicit /dev/dri/renderD<number>; no default")
    args = ap.parse_args()
    if platform.system() != "Linux" or platform.machine() not in ("aarch64", "x86_64"):
        ap.error("only reviewed Linux aarch64/x86_64 ioctl layouts supported")
    if not re.fullmatch(r"/dev/dri/renderD[0-9]+", args.device):
        ap.error("explicit canonical render-node path required")
    fd = os.open(args.device, os.O_RDONLY | os.O_CLOEXEC | os.O_NOFOLLOW)
    try:
        st = os.fstat(fd)
        if not stat.S_ISCHR(st.st_mode) or os.major(st.st_rdev) != 226:
            raise RuntimeError("not a DRM character device")
        sysdev = Path(f"/sys/dev/char/{os.major(st.st_rdev)}:{os.minor(st.st_rdev)}")
        driver = (sysdev / "device/driver").resolve(strict=True).name
        if driver != "etnaviv":
            raise RuntimeError(f"expected etnaviv driver, got {driver!r}")
        result = {"schema": 1, "scope": "cached identity only; no workload or idle proof",
                  "kernel": platform.release(), "device": args.device,
                  "device_number": f"{os.major(st.st_rdev)}:{os.minor(st.st_rdev)}",
                  "cores": collect(fd)}
        result["runtime_pm"] = {}
        for name in ("38000000.gpu", "38008000.gpu"):
            base = Path("/sys/bus/platform/devices") / name
            fields = {}
            for field in ("runtime_status", "runtime_active_time", "runtime_suspended_time"):
                try:
                    fields[field] = (base / "power" / field).read_text().strip()
                except OSError as exc:
                    fields[field] = {"unavailable_errno": exc.errno}
            result["runtime_pm"][name] = fields
        print(json.dumps(result, indent=2, sort_keys=True))
    finally:
        os.close(fd)


if __name__ == "__main__":
    main()
