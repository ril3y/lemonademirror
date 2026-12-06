#!/usr/bin/env python3
"""Install a pinned ARM64 UI data artifact into a staged image, never execute it.

An unreleased lock emits an explicit unavailable receipt and performs no fetch.
The only supported artifact is a bounded tar.gz with a strict file manifest;
there are no package maintainer scripts or bundled Qt/Mesa dependencies.
"""
import argparse
import gzip
import hashlib
import io
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import struct
import tarfile
import tempfile
from urllib.parse import urlsplit
import urllib.request

MAX_COMPRESSED = 64 * 1024**2
MAX_EXPANDED = 128 * 1024**2
MAX_FILES = 512
ABI = {'distribution': 'debian-trixie', 'architecture': 'arm64', 'qt': '6.8.2',
       'display': 'wayland', 'graphics': 'opengl-es2'}
ENTRY = 'bin/lumenos-ui'


def sha(data):
    return hashlib.sha256(data).hexdigest()


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError('duplicate JSON field: ' + key)
        result[key] = value
    return result


def parse_json(data):
    return json.loads(data, object_pairs_hook=unique_object)


def check_lock(lock):
    if not isinstance(lock, dict) or lock.get('schema') != 1 or lock.get('project') != 'lumenos-ui' or lock.get('runtime_abi') != ABI:
        raise ValueError('unsupported UI lock/project/runtime ABI')
    if lock.get('status') == 'unreleased' and lock.get('release') is None:
        return None
    release = lock.get('release')
    if lock.get('status') != 'pinned' or not isinstance(release, dict):
        raise ValueError('UI lock must be explicitly unreleased or pinned')
    for key, pattern in [('tag', r'v[0-9]+\.[0-9]+\.[0-9]+(?:-[A-Za-z0-9.-]+)?'),
                         ('source_commit', r'[0-9a-f]{40}'), ('sha256', r'[0-9a-f]{64}')]:
        if not isinstance(release.get(key), str) or not re.fullmatch(pattern, release[key]):
            raise ValueError('invalid pinned UI ' + key)
    url = urlsplit(release.get('url', ''))
    if url.scheme != 'https' or not url.hostname or url.username or url.password or url.fragment or url.query:
        raise ValueError('UI release needs a credential-free HTTPS artifact URL')
    if release.get('format') != 'tar.gz' or type(release.get('bytes')) is not int or not 0 < release['bytes'] <= MAX_COMPRESSED:
        raise ValueError('UI archive type/length outside contract')
    return release


def safe_name(name):
    if not isinstance(name, str) or not name or '\\' in name or '\0' in name:
        raise ValueError('invalid UI member name')
    path = PurePosixPath(name)
    if path.is_absolute() or '..' in path.parts or path.as_posix() != name or name == '.':
        raise ValueError('noncanonical/escaping UI member: ' + name)
    return name


def validate_archive(data, lock):
    release = check_lock(lock)
    if release is None or len(data) != release['bytes'] or sha(data) != release['sha256']:
        raise ValueError('UI archive does not match externally pinned size/SHA256')
    with gzip.GzipFile(fileobj=io.BytesIO(data)) as stream:
        expanded = stream.read(MAX_EXPANDED + 1)
    if len(expanded) > MAX_EXPANDED:
        raise ValueError('UI archive exceeds expansion limit')
    files, names = {}, set()
    with tarfile.open(fileobj=io.BytesIO(expanded), mode='r:') as archive:
        for index, member in enumerate(archive):
            if index >= MAX_FILES:
                raise ValueError('too many UI archive members')
            name = safe_name(member.name.rstrip('/') if member.isdir() else member.name)
            if name in names:
                raise ValueError('duplicate UI archive member: ' + name)
            names.add(name)
            if name == 'release.json':
                raise ValueError('release.json is reserved for the image-owned receipt')
            if member.isdir():
                continue
            if not member.isfile() or member.mode & 0o7000:
                raise ValueError('UI links/devices/special modes are forbidden')
            if not 0 < member.size <= MAX_EXPANDED:
                raise ValueError('UI file length outside contract')
            data_file = archive.extractfile(member).read(member.size + 1)
            if len(data_file) != member.size:
                raise ValueError('short UI member')
            files[name] = (data_file, member.mode & 0o777)
    if 'manifest.json' not in files:
        raise ValueError('UI release has no manifest')
    if files['manifest.json'][1] != 0o644:
        raise ValueError('UI manifest must be mode0644')
    if len(files['manifest.json'][0]) > 1024**2:
        raise ValueError('UI manifest exceeds metadata limit')
    manifest = parse_json(files['manifest.json'][0])
    if not isinstance(manifest, dict):
        raise ValueError('UI manifest must be an object')
    expected = {'schema': 1, 'project': 'lumenos-ui', 'version': release['tag'][1:],
                'source_commit': release['source_commit'], 'runtime_abi': ABI, 'entrypoint': ENTRY}
    for key, value in expected.items():
        if manifest.get(key) != value:
            raise ValueError('UI manifest differs from pinned invocation: ' + key)
    declared = manifest.get('files')
    if not isinstance(declared, dict) or set(declared) != set(files) - {'manifest.json'}:
        raise ValueError('UI payload and declared file set disagree')
    if ENTRY not in declared or 'share/licenses/lumenos-ui/LICENSE' not in declared:
        raise ValueError('UI release requires entrypoint and license notice')
    for name, record in declared.items():
        safe_name(name)
        if name != ENTRY and not name.startswith('share/'):
            raise ValueError('UI resources must remain under share/; no bundled Qt/Mesa or system files')
        body, mode = files[name]
        if not isinstance(record, dict) or type(record.get('bytes')) is not int or record.get('sha256') != sha(body) or record.get('bytes') != len(body):
            raise ValueError('UI file digest/length mismatch: ' + name)
        want_mode = 0o755 if name == ENTRY else 0o644
        if record.get('mode') != want_mode or mode != want_mode:
            raise ValueError('UI file mode mismatch: ' + name)
    executable = files[ENTRY][0]
    if len(executable) < 64 or executable[:6] != b'\x7fELF\x02\x01' or struct.unpack_from('<H', executable, 18)[0] != 183 or struct.unpack_from('<H', executable, 16)[0] not in (2, 3):
        raise ValueError('UI executable must be native little-endian AArch64 ELF')
    return files, manifest


def install_payload(root, files, receipt):
    root = root.resolve(strict=True)
    if root == Path('/') or not root.is_dir():
        raise ValueError('UI destination must be a staged image root, never /')
    opt = root / 'opt'
    if opt.is_symlink():
        raise ValueError('image /opt must not be a symlink')
    opt.mkdir(mode=0o755, exist_ok=True)
    opt.chmod(0o755)
    target = opt / 'lumenos-ui'
    if os.path.lexists(target):
        raise ValueError('refusing to overwrite an existing UI generation')
    staging = Path(tempfile.mkdtemp(prefix='.ui-stage-', dir=opt))
    try:
        for name, (body, mode) in sorted(files.items()):
            path = staging / name
            path.parent.mkdir(parents=True, mode=0o755, exist_ok=True)
            with path.open('xb') as stream:
                stream.write(body)
            path.chmod(mode)
        (staging / 'release.json').write_text(json.dumps(receipt, indent=2, sort_keys=True) + '\n')
        (staging / 'release.json').chmod(0o644)
        for path in staging.rglob('*'):
            if path.is_dir(): path.chmod(0o755)
        staging.chmod(0o755)
        os.rename(staging, target)  # one visible image-build generation, not a live updater
    finally:
        if staging.exists(): shutil.rmtree(staging)


def prepare(lock, root, work, archive=None, lock_digest=None):
    release = check_lock(lock)
    if release is None:
        if os.path.lexists(root / 'opt/lumenos-ui'):
            raise ValueError('unreleased UI profile contains an unexpected app')
        return {'schema': 1, 'state': 'unavailable', 'reason': 'no-pinned-release',
                'project': 'lumenos-ui', 'runtime_abi': ABI, 'hardware_qualified': False}
    work.mkdir(parents=True, exist_ok=False)
    if archive is None:
        archive = work / 'release.tar.gz'
        with urllib.request.urlopen(release['url'], timeout=120) as src, archive.open('xb') as dst:
            # Never stream more than the pinned length, including an excess-byte check.
            remaining = release['bytes'] + 1
            while remaining:
                chunk = src.read(min(1024**2, remaining))
                if not chunk: break
                dst.write(chunk); remaining -= len(chunk)
    with archive.open('rb') as stream:
        data = stream.read(release['bytes'] + 1)
    files, manifest = validate_archive(data, lock)
    receipt = {'schema': 1, 'project': 'lumenos-ui', 'state': 'installed',
               'release': release, 'runtime_abi': ABI, 'entrypoint': ENTRY,
               'lock_sha256': lock_digest or sha(json.dumps(lock, sort_keys=True).encode()),
               'files': {n: {'sha256': sha(body), 'bytes': len(body), 'mode': mode}
                         for n, (body, mode) in sorted(files.items())},
               'hardware_qualified': False, 'runtime_rendering': 'not tested by image build'}
    install_payload(root, files, receipt)
    return receipt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--lock', type=Path, required=True)
    parser.add_argument('--root', type=Path, required=True)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--receipt', type=Path, required=True)
    parser.add_argument('--archive', type=Path, help='offline local copy; still checked against release pin')
    args = parser.parse_args()
    lock_bytes = args.lock.read_bytes()
    receipt = prepare(parse_json(lock_bytes), args.root, args.work, args.archive, sha(lock_bytes))
    receipt['lock_sha256'] = sha(lock_bytes)
    args.receipt.write_text(json.dumps(receipt, indent=2, sort_keys=True) + '\n')
    print('UI ' + receipt['state'] + '; runtime/visible-frame qualification not implied')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, KeyError, tarfile.TarError) as error:
        raise SystemExit('UI preparation REFUSED: ' + str(error))
