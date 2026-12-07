#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Run native CPU-only checks. Refuse cross-built binaries BEFORE execution."""
import json
from pathlib import Path
import platform
import re
import struct
import subprocess
import sys


def main():
    binary = Path(sys.argv[1]).resolve(strict=True)
    with binary.open('rb') as stream:
        header = stream.read(64)
    native = {'x86_64': 62, 'aarch64': 183}.get(platform.machine())
    if (len(header) != 64 or header[:6] != b'\x7fELF\x02\x01' or
            native is None or struct.unpack_from('<H', header, 18)[0] != native):
        raise ValueError('refusing non-native/non-ELF64-LE binary; no execution performed')
    symbols = subprocess.run(['nm', '-u', str(binary)], check=True,
                             capture_output=True, text=True, timeout=5).stdout
    forbidden = {'open', 'open64', 'openat', 'ioctl', 'mmap', 'dlopen', 'system',
                 'execve', 'socket', 'connect', 'drmCommandWriteRead', 'drmIoctl'}
    imports = {line.split()[-1].split('@')[0] for line in symbols.splitlines() if line.split()}
    if imports & forbidden or re.search(r'\b(?:egl|gbm_|drm[A-Z]|etna_cmd_stream_flush)', symbols):
        raise ValueError('unexpected device/loader/transport import')
    run = subprocess.run([str(binary), '--selftest'], check=True,
                         capture_output=True, text=True, timeout=10)
    result = json.loads(run.stdout)
    if result.get('result') != 'pass' or result.get('device_transport') is not False:
        raise ValueError('host suite did not pass')
    caps = json.loads(subprocess.run([str(binary), '--capabilities'], check=True,
                      capture_output=True, text=True, timeout=5).stdout)
    if (caps.get('packet_families') != ['clear', 'copy', 'premultiplied-over-opacity255'] or
            caps.get('gpu_qualified') is not False):
        raise ValueError('unexpected capability promotion')
    for args in (['--device', '/dev/dri/renderD128'], ['--submit'], []):
        refused = subprocess.run([str(binary), *args], capture_output=True, text=True, timeout=5)
        if refused.returncode != 2:
            raise ValueError('unexpected device/submit/implicit default mode')
    print(json.dumps({**result, 'native_machine': platform.machine(),
                      'device_import_audit': 'pass', 'device_cli_modes': 'absent'}, sort_keys=True))


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError) as exc:
        print(f'REFUSED: {exc}', file=sys.stderr)
        raise SystemExit(2)
