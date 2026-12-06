#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Only runs the native fake-device checker; never a device/ARM executable."""
import json
from pathlib import Path
import platform
import struct
import subprocess
import sys
from fixtures import fixtures

def main():
    p = Path(sys.argv[1]).resolve(strict=True)
    if p.name != 'le2d-transport-host':
        raise ValueError('only the fake-device checker can run')
    head = p.read_bytes()[:64]
    arch = {'x86_64': 62, 'aarch64': 183}.get(platform.machine())
    if len(head) != 64 or head[:6] != b'\x7fELF\x02\x01' or arch is None or struct.unpack_from('<H', head, 18)[0] != arch:
        raise ValueError('non-native executable refused before binfmt')
    symbols = subprocess.run(['nm', '-u', str(p)], check=True, capture_output=True, text=True, timeout=5).stdout
    names = {x.split()[-1].split('@')[0] for x in symbols.splitlines() if x.split()}
    if names & {'open', 'open64', 'openat', 'ioctl', 'mmap', 'munmap', 'poll', 'ppoll', 'socket', 'connect', 'execve', 'system', 'dlopen'}:
        raise ValueError('fake-device checker has device/loader imports')
    r = subprocess.run([str(p)], capture_output=True, text=True, timeout=15)
    if r.returncode:
        raise ValueError(r.stderr.strip() or 'host checker returned failure')
    result = json.loads(r.stdout)
    expected = [{k: f[k] for k in ('case', 'source_crc32', 'initial_crc32', 'expected_crc32')} for f in fixtures()]
    if result.get('fixtures') != expected:
        raise ValueError('C fixtures disagree with independent Python construction/equations')
    if not result.get('pass') or result.get('device_execution') is not False:
        raise ValueError('host checker failed')
    print(json.dumps(result, sort_keys=True))

if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError) as e:
        print(f'REFUSED: {e}', file=sys.stderr)
        raise SystemExit(2)
