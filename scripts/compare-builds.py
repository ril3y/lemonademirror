#!/usr/bin/env python3
"""Compare every regular release-bundle file by bytes. A failure is not a pass."""
import argparse
import hashlib
import json
from pathlib import Path


def inventory(root):
    result = {}
    for path in sorted(root.rglob('*')):
        if path.is_symlink():
            raise ValueError('release comparison refuses symlinks: ' + str(path))
        if path.is_file():
            with path.open('rb') as stream:
                result[str(path.relative_to(root))] = hashlib.file_digest(stream, 'sha256').hexdigest()
    if not result:
        raise ValueError('empty release bundle: ' + str(root))
    return result


def compare(first, second):
    a, b = inventory(first), inventory(second)
    differing = {name: {'first': a.get(name), 'second': b.get(name)}
                 for name in sorted(a.keys() | b.keys()) if a.get(name) != b.get(name)}
    return {'schema': 1, 'scope': 'every generic bundle regular file, exact bytes',
            'byte_identical': not differing, 'differences': differing, 'files_compared': len(a.keys() | b.keys()),
            'hardware_qualified': False}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('first', type=Path); parser.add_argument('second', type=Path)
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    result = compare(args.first, args.second)
    args.report.write_text(json.dumps(result, sort_keys=True, indent=2) + '\n')
    print('PASS byte-identical' if result['byte_identical'] else 'FAIL: builds differ; inspect ' + str(args.report))
    return 0 if result['byte_identical'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
