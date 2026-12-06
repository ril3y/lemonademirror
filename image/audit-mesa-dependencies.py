#!/usr/bin/env python3
"""Static staged-root dependency/version audit. Never ldd/dlopen/execute target ELF.

This models the declared private prefix + standard Debian arm64 directories.
It does not emulate ld.so.cache/hwcaps, resolve every dynamic symbol, run IFUNCs,
load plugins or establish EGL/DRM/playback readiness.
"""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess

REPO = Path(__file__).resolve().parents[1]


def load(name, relative):
    spec = importlib.util.spec_from_file_location(name, REPO / relative)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


PROFILE = load('dependency_image_paths', 'image/check-image-profile.py')
PREP = load('dependency_mesa_policy', 'image/prepare-mesa.py')


def parse_versions(text):
    definitions, needs = set(), {}
    mode, provider = None, None
    for line in text.splitlines():
        if line.startswith('Version definition section'):
            mode, provider = 'definitions', None
        elif line.startswith('Version needs section'):
            mode, provider = 'needs', None
        elif line.startswith('Version symbols section'):
            mode, provider = None, None
        file = re.search(r'\bFile:\s+(\S+)', line)
        if mode == 'needs' and file:
            provider = file.group(1)
            needs.setdefault(provider, set())
        name = re.search(r'\bName:\s+(\S+)', line)
        if name and mode == 'definitions':
            definitions.add(name.group(1))
        elif name and mode == 'needs':
            if provider is None:
                raise ValueError('version need has no provider')
            needs[provider].add(name.group(1))
    return definitions, needs


def read_elf(path):
    with path.open('rb') as stream:
        head = stream.read(64)
    if len(head) != 64 or head[:6] != b'\x7fELF\x02\x01' or int.from_bytes(head[16:18], 'little') != 3 or int.from_bytes(head[18:20], 'little') != 183:
        raise ValueError('dependency is not ELF64 little-endian AArch64 DSO: ' + str(path))
    tool = shutil.which('readelf') or shutil.which('aarch64-linux-gnu-readelf')
    if tool is None:
        raise ValueError('host readelf is required')
    text = subprocess.run([tool, '-W', '-d', '-V', str(path)], check=True,
                          capture_output=True, text=True, timeout=30,
                          env={'PATH': os.defpath, 'LC_ALL': 'C'}).stdout
    if re.search(r'\((?:RPATH|RUNPATH)\)', text):
        raise ValueError('RPATH/RUNPATH outside this audit model: ' + str(path))
    definitions, needs = parse_versions(text)
    with path.open('rb') as stream:
        digest = hashlib.file_digest(stream, 'sha256').hexdigest()
    return {'needed': re.findall(r'\(NEEDED\).*?\[([^\]]+)\]', text),
            'definitions': definitions, 'requires': needs,
            'bytes': path.stat().st_size, 'sha256': digest}


def resolve_needed(root, name, prefix):
    if not name or name in ('.', '..') or '/' in name or '\\' in name:
        raise ValueError('unsupported dependency SONAME: ' + name)
    # GBM_BACKENDS_PATH is for loading the backend, not its DT_NEEDED children.
    for directory in [prefix + '/lib', 'lib/aarch64-linux-gnu',
                      'usr/lib/aarch64-linux-gnu', 'lib', 'usr/lib']:
        try:
            path = PROFILE.image_path(root, directory + '/' + name)
        except FileNotFoundError:
            continue
        if stat.S_ISREG(path.stat().st_mode):
            return path
    raise ValueError('dependency absent from staged-root search paths: ' + name)


def audit_graph(root, seeds, prefix, reader=read_elf):
    root = Path(root).resolve(strict=True)
    queue, objects, edges = list(seeds), {}, {}
    while queue:
        path = queue.pop(0)
        path.relative_to(root)
        if path in objects:
            continue
        if len(objects) >= 128:
            raise ValueError('dependency graph exceeds audit bound')
        metadata = reader(path)
        objects[path] = metadata
        providers = {name: resolve_needed(root, name, prefix) for name in metadata['needed']}
        edges[path] = providers
        queue.extend(providers.values())
    for consumer, metadata in objects.items():
        for name, required in metadata['requires'].items():
            if name not in edges[consumer]:
                raise ValueError('version provider not a direct dependency: ' + name)
            missing = required - objects[edges[consumer][name]]['definitions']
            if missing:
                raise ValueError('missing dependency versions: ' + name + ': ' + ', '.join(sorted(missing)))
    return {'schema': 1, 'status': 'static-dependency-version-pass',
            'scope': 'declared search paths and exact GNU version names only; not dynamic linkage/runtime',
            'target_ELF_executed': False, 'DRM_or_GPU_opened': False,
            'dynamic_symbol_resolution_checked': False, 'loader_cache_and_hwcaps_modeled': False,
            'objects': [{'path': str(path.relative_to(root)), 'bytes': m['bytes'], 'sha256': m['sha256'],
                         'providers': {n: str(p.relative_to(root)) for n, p in sorted(edges[path].items())},
                         'required_versions': {n: sorted(v) for n, v in sorted(m['requires'].items())}}
                        for path, m in sorted(objects.items())]}


def audit(root):
    root = Path(root).resolve(strict=True)
    if root == Path('/'):
        raise ValueError('explicit staged image root required, not host /')
    lock = json.loads((REPO / 'build/locks/mesa.json').read_text())
    PREP.check_lock(lock)
    prefix = lock['install_prefix'].lstrip('/')
    receipt = json.loads(PROFILE.image_path(root, prefix + '/component.json').read_text())
    PREP.validate_receipt(receipt, lock)
    seeds = []
    for name in PREP.LIBRARIES:
        path = PROFILE.image_path(root, prefix + '/' + name)
        with path.open('rb') as stream:
            digest = hashlib.file_digest(stream, 'sha256').hexdigest()
        if digest != receipt['files'][name]['sha256'] or path.stat().st_size != receipt['files'][name]['bytes']:
            raise ValueError('staged Mesa bytes differ from receipt')
        seeds.append(path)
    result = audit_graph(root, seeds, prefix)
    result['mesa_receipt_sha256'] = receipt_digest(receipt)
    validate_report(result, receipt)
    return result


def receipt_digest(receipt):
    return hashlib.sha256(json.dumps(receipt, sort_keys=True, separators=(',', ':')).encode()).hexdigest()


def validate_report(report, receipt):
    """Bind the static build receipt without turning it into a runtime claim."""
    expected = {'schema': 1, 'status': 'static-dependency-version-pass',
                'target_ELF_executed': False, 'DRM_or_GPU_opened': False,
                'dynamic_symbol_resolution_checked': False, 'loader_cache_and_hwcaps_modeled': False,
                'mesa_receipt_sha256': receipt_digest(receipt)}
    if not isinstance(report, dict) or any(report.get(k) != v for k, v in expected.items()):
        raise ValueError('static dependency report identity/scope mismatch')
    objects = report.get('objects')
    if not isinstance(objects, list) or not 4 <= len(objects) <= 128:
        raise ValueError('static dependency report missing bounded objects')
    records = {}
    for item in objects:
        if not isinstance(item, dict):
            raise ValueError('invalid dependency object')
        name = item.get('path')
        PREP.canonical(name)
        if name in records or type(item.get('bytes')) is not int or item['bytes'] <= 0 or not re.fullmatch(r'[0-9a-f]{64}', str(item.get('sha256', ''))):
            raise ValueError('invalid/duplicate dependency object record')
        records[name] = item
    for item in objects:
        providers, needs = item.get('providers'), item.get('required_versions')
        if not isinstance(providers, dict) or not isinstance(needs, dict) or not set(needs) <= set(providers):
            raise ValueError('dependency report missing provider bindings')
        for name, path in providers.items():
            if not isinstance(name, str) or not name or '/' in name or '\\' in name or not isinstance(path, str) or path not in records:
                raise ValueError('dependency provider absent from report')
        for versions in needs.values():
            if not isinstance(versions, list) or any(not isinstance(v, str) or not v for v in versions):
                raise ValueError('invalid dependency version names')
    prefix = receipt['prefix'].lstrip('/')
    for name in PREP.LIBRARIES:
        record = records.get(prefix + '/' + name, {})
        if any(record.get(k) != receipt['files'][name][k] for k in ('bytes', 'sha256')):
            raise ValueError('static dependency report missing/different Mesa seed')
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, required=True)
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    result = audit(args.root)
    with args.report.open('x') as stream:
        stream.write(json.dumps(result, sort_keys=True, indent=2) + '\n')
    print('PASS static dependency/version checks only; no target execution')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        raise SystemExit('dependency audit refused: ' + str(error))
