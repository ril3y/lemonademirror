#!/usr/bin/env python3
"""Read-only checks for this PINNED unstripped Mesa26.3.1 candidate, no GPU access."""
import json
import pathlib
import re
import subprocess
import sys

if len(sys.argv) != 3:
    raise SystemExit('usage: verify-layout.py PAYLOAD_DIR BUILD_OPTIONS_JSON')
root = pathlib.Path(sys.argv[1]).resolve(strict=True)
options = {x['name']: x['value'] for x in json.loads(pathlib.Path(sys.argv[2]).read_text())}
prefix = '/home/mirror/mesa-candidates/mesa-26.3.1-nv12-r1'
expected = {
    'prefix': prefix, 'gallium-drivers': ['etnaviv'], 'egl': 'enabled',
    'gbm': 'enabled', 'glvnd': 'enabled', 'llvm': 'disabled',
    'gallium-rusticl': False, 'vulkan-drivers': [], 'glx': 'disabled',
    'platforms': ['wayland'], 'legacy-wayland': ['bind-wayland-display'],
    'unversion-libgallium': False,
}
for name, value in expected.items():
    if options.get(name) != value:
        raise SystemExit(f'unexpected {name}: {options.get(name)!r}; expected {value!r}')
required = [
    'lib/libEGL_mesa.so.0', 'lib/libgbm.so.1', 'lib/libgallium-26.3.1.so',
    'lib/gbm/dri_gbm.so', 'share/glvnd/egl_vendor.d/50_mesa.json',
]
for name in required:
    if not (root / name).is_file():
        raise SystemExit(f'required candidate component missing: {name}')
for item in root.rglob('*'):
    if item.is_symlink():
        try:
            item.resolve(strict=True).relative_to(root)
        except (ValueError, FileNotFoundError) as exc:
            raise SystemExit(f'escaping/broken candidate symlink: {item}: {exc}')
for item in (root / 'lib').rglob('*'):
    if item.is_file() and not item.is_symlink():
        with item.open('rb') as stream:
            header = stream.read(20)
        if header[:4] == b'\x7fELF' and (
            len(header) < 20 or header[4:6] != b'\x02\x01'
            or int.from_bytes(header[18:20], 'little') != 183
        ):
            raise SystemExit(f'not ELF64 little-endian AArch64: {item}')
vendor = json.loads((root / required[-1]).read_text())
if vendor['ICD']['library_path'] not in ('libEGL_mesa.so.0', prefix + '/lib/libEGL_mesa.so.0'):
    raise SystemExit('unexpected GLVND vendor library path')

def needed(name):
    output = subprocess.check_output(['readelf', '-d', str(root / name)], text=True)
    return re.findall(r'\(NEEDED\).*?\[([^\]]+)\]', output)

dependencies = {name: needed(name) for name in required[:4]}
for name in ('lib/libEGL_mesa.so.0', 'lib/gbm/dri_gbm.so'):
    if 'libgallium-26.3.1.so' not in dependencies[name]:
        raise SystemExit(f'{name} does not directly depend on pinned libgallium')
if 'libgbm.so.1' not in dependencies['lib/libEGL_mesa.so.0']:
    raise SystemExit('candidate EGL does not depend on expected GBM ABI')
symbol_text = subprocess.check_output(
    ['readelf', '-Ws', str(root / 'lib/libgallium-26.3.1.so')], text=True)
defined = set()
for line in symbol_text.splitlines():
    fields = line.split()
    if len(fields) >= 8 and fields[0].endswith(':') and fields[6] != 'UND':
        defined.add(fields[7].split('@')[0])
symbols = {
    'driCreateNewScreen3', 'pipe_etnaviv_create_screen', 'pipe_kmsro_create_screen',
    'etna_drm_screen_create_renderonly', 'kmsro_drm_screen_create',
}
if symbols - defined:
    raise SystemExit(f'expected unstripped driver/RO symbols absent: {sorted(symbols - defined)}')
print(json.dumps({
    'layout': 'Mesa26.3.1 directly linked libgallium plus private GBM backend',
    'legacy_dri_aliases_required': False,
    'options_checked': expected, 'defined_symbols_checked': sorted(symbols),
    'needed': dependencies,
    'scope': 'static layout/linkage only; target ABI and GPU operation unqualified',
}, indent=2))
