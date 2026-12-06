#!/usr/bin/env python3
"""Target dynamic-link preflight: loads DSOs, calls NO EGL/GBM/DRM entry points."""
import ctypes
import json
import os
import pathlib
import sys

if len(sys.argv) != 2:
    raise SystemExit('usage: run-candidate.sh PREFIX python3 target-abi-probe.py PREFIX')
root = pathlib.Path(sys.argv[1]).resolve(strict=True)
if os.environ.get('LD_LIBRARY_PATH') != str(root / 'lib'):
    raise SystemExit('run through the reviewed candidate wrapper')
libraries = [
    'lib/libgallium-26.3.1.so', 'lib/libgbm.so.1',
    'lib/gbm/dri_gbm.so', 'lib/libEGL_mesa.so.0',
]
handles = []
try:
    for name in libraries:
        handles.append(ctypes.CDLL(str(root / name), mode=os.RTLD_NOW | os.RTLD_LOCAL))
except OSError as exc:
    raise SystemExit(f'dynamic-link gate FAILED: {exc}')
maps = pathlib.Path('/proc/self/maps').read_text().splitlines()
paths = set()
for line in maps:
    fields = line.split(maxsplit=5)
    if len(fields) == 6 and fields[5].startswith('/'):
        paths.add(fields[5])
private = {}
for name in libraries:
    resolved = str((root / name).resolve(strict=True))
    if resolved not in paths:
        raise SystemExit(f'expected candidate DSO not mapped: {resolved}')
    private[name] = resolved
for name in paths:
    basename = pathlib.Path(name).name
    if basename.startswith(('libgallium', 'libgbm.', 'libEGL_mesa.')) or basename == 'dri_gbm.so':
        try:
            pathlib.Path(name).resolve(strict=True).relative_to(root)
        except (ValueError, FileNotFoundError):
            raise SystemExit(f'mixed Mesa internals mapped: {name}')
print(json.dumps({
    'dynamic_link': 'PASS: RTLD_NOW for four actual candidate DSOs',
    'private_mesa_paths': private,
    'all_mapped_paths': sorted(paths),
    'scope': 'link/symbol-version resolution only; no EGL init, GBM device, context, renderer or display proof',
}, indent=2))
