#!/usr/bin/env python3
"""Materialize locked public userspace inputs, without installing or executing them."""
import argparse
import hashlib
import json
from pathlib import Path
import urllib.request

LOCK = Path(__file__).resolve().parents[1] / 'build/locks/userspace.json'


def fetch(url, path, want, offline=False):
    if not path.exists():
        if offline:
            raise ValueError('offline input missing: ' + str(path))
        tmp = path.with_name(path.name + '.download')
        with urllib.request.urlopen(url, timeout=120) as src, tmp.open('xb') as dst:
            while data := src.read(1024 * 1024):
                dst.write(data)
        if hashlib.sha256(tmp.read_bytes()).hexdigest() != want:
            raise ValueError('download hash mismatch: ' + str(path))
        tmp.replace(path)
    if path.is_symlink() or not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != want:
        raise ValueError('locked input mismatch: ' + str(path))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--directory', type=Path, required=True)
    parser.add_argument('--offline', action='store_true')
    args = parser.parse_args()
    lock = json.loads(LOCK.read_text())
    args.directory.mkdir(parents=True, exist_ok=True)
    receipts = []
    for number, (url, sha) in enumerate(sorted(lock['inrelease_sha256'].items())):
        path = args.directory / f'InRelease-{number}'
        fetch(url, path, sha, args.offline)
        receipts.append({'url': url, 'sha256': sha})
    wheels = args.directory / 'wheels'; wheels.mkdir(exist_ok=True)
    requirements = []
    for wheel in lock['wheels']:
        fetch(wheel['url'], wheels / wheel['filename'], wheel['sha256'], args.offline)
        requirements.append(f'{wheel["name"]}=={wheel["version"]} --hash=sha256:{wheel["sha256"]}')
    (wheels / 'requirements.txt').write_text('\n'.join(requirements) + '\n')
    (args.directory / 'userspace-inputs.json').write_text(json.dumps({
        'schema': 1, 'lock_sha256': hashlib.sha256(LOCK.read_bytes()).hexdigest(),
        'releases': receipts, 'wheels': lock['wheels']}, indent=2, sort_keys=True) + '\n')
    print('PASS locked snapshot metadata and ARM64 wheels; no install performed')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, KeyError) as error:
        raise SystemExit('REFUSED: ' + str(error))
