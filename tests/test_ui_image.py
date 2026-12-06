#!/usr/bin/env python3
"""Pinned UI payload and client-environment tests; no Qt execution or display."""
import copy
import hashlib
import importlib.machinery
import importlib.util
import io
import json
import os
from pathlib import Path
import stat
import struct
import tarfile
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

REPO = Path(__file__).resolve().parents[1]


def load(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(REPO / path))
    spec = importlib.util.spec_from_loader(name, loader)
    module = importlib.util.module_from_spec(spec); loader.exec_module(module)
    return module


PREP = load('ui_prepare', 'image/prepare-ui-release.py')
LAUNCH = load('ui_launch', 'rootfs/overlay/usr/local/sbin/lumenos-ui-launch')
PACKAGES = load('ui_packages', 'image/check-image-packages.py')


def artifact(machine=183, manifest_change=None, extra=None):
    elf = bytearray(64); elf[:6] = b'\x7fELF\x02\x01'
    struct.pack_into('<HH', elf, 16, 3, machine)
    files = {'bin/lumenos-ui': (bytes(elf), 0o755),
             'share/licenses/lumenos-ui/LICENSE': (b'fixture license, not a real app', 0o644)}
    manifest = {'schema': 1, 'project': 'lumenos-ui', 'version': '0.1.0',
                'source_commit': 'a' * 40, 'runtime_abi': PREP.ABI,
                'entrypoint': 'bin/lumenos-ui', 'files': {name: {
                    'sha256': PREP.sha(body), 'bytes': len(body), 'mode': mode}
                    for name, (body, mode) in files.items()}}
    if manifest_change: manifest_change(manifest)
    files['manifest.json'] = (json.dumps(manifest).encode(), 0o644)
    stream = io.BytesIO()
    with tarfile.open(fileobj=stream, mode='w:gz') as tar:
        for name, (body, mode) in files.items():
            info = tarfile.TarInfo(name); info.mode = mode; info.size = len(body)
            tar.addfile(info, io.BytesIO(body))
        if extra:
            tar.addfile(*extra)
    data = stream.getvalue()
    lock = {'schema': 1, 'project': 'lumenos-ui', 'status': 'pinned',
            'runtime_abi': PREP.ABI, 'release': {'tag': 'v0.1.0', 'source_commit': 'a' * 40,
                'sha256': PREP.sha(data), 'bytes': len(data), 'format': 'tar.gz',
                'url': 'https://example.invalid/releases/v0.1.0/lumenos-ui-arm64.tar.gz'}}
    return data, lock


class UiContracts(unittest.TestCase):
    def test_unreleased_does_not_fetch_or_install_a_scaffold(self):
        lock = json.loads((REPO / 'build/locks/lumenos-ui.json').read_text())
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(PREP.urllib.request, 'urlopen') as fetch:
            root = Path(tmp)
            result = PREP.prepare(lock, root, root / 'unused-work')
            self.assertEqual(result['state'], 'unavailable'); fetch.assert_not_called()
            self.assertFalse((root / 'opt/lumenos-ui').exists())

    def test_good_payload_installs_and_is_bound_to_producer_lock(self):
        data, lock = artifact()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp); archive = root / 'release.tar.gz'; archive.write_bytes(data)
            receipt = PREP.prepare(lock, root, root / 'work', archive)
            self.assertEqual(receipt['release']['sha256'], PREP.sha(data))
            got = LAUNCH.installed_release(root / 'opt/lumenos-ui', owner=os.geteuid(), trust_root=root)
            self.assertEqual(got, receipt)

    def test_archive_pin_mismatch_refuses_before_image_mutation(self):
        data, lock = artifact(); lock['release']['sha256'] = '0' * 64
        with self.assertRaisesRegex(ValueError, 'externally pinned'): PREP.validate_archive(data, lock)

    def test_wrong_architecture_and_manifest_source_rejected(self):
        data, lock = artifact(machine=62)
        with self.assertRaisesRegex(ValueError, 'AArch64'): PREP.validate_archive(data, lock)
        data, lock = artifact(manifest_change=lambda m: m.update(source_commit='b' * 40))
        with self.assertRaisesRegex(ValueError, 'source_commit'): PREP.validate_archive(data, lock)

    def test_release_tag_cannot_hide_wrong_runtime_abi(self):
        data, lock = artifact(manifest_change=lambda m: m.update(runtime_abi={**PREP.ABI, 'qt': '6.9.0'}))
        with self.assertRaisesRegex(ValueError, 'runtime_abi'): PREP.validate_archive(data, lock)

    def test_traversal_link_duplicate_and_reserved_receipt_rejected(self):
        for name, kind in [('../escape', tarfile.REGTYPE), ('share/link', tarfile.SYMTYPE),
                           ('bin/lumenos-ui', tarfile.REGTYPE), ('release.json', tarfile.REGTYPE)]:
            info = tarfile.TarInfo(name); info.type = kind; info.size = 1 if kind == tarfile.REGTYPE else 0
            info.linkname = '/outside'; info.mode = 0o644
            data, lock = artifact(extra=(info, io.BytesIO(b'x') if info.size else None))
            with self.subTest(name=name), self.assertRaises(ValueError): PREP.validate_archive(data, lock)

    def test_declared_file_hash_is_checked_not_just_manifest_identity(self):
        data, lock = artifact(manifest_change=lambda m: m['files']['bin/lumenos-ui'].update(sha256='0' * 64))
        with self.assertRaisesRegex(ValueError, 'digest'): PREP.validate_archive(data, lock)

    def test_ui_tampering_and_group_writable_payload_refused_at_launch(self):
        data, lock = artifact()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp); arc = root / 'release.tar.gz'; arc.write_bytes(data)
            PREP.prepare(lock, root, root / 'work', arc)
            executable = root / 'opt/lumenos-ui/bin/lumenos-ui'
            executable.chmod(0o775)
            with self.assertRaisesRegex(ValueError, 'trusted/owned'):
                LAUNCH.installed_release(root / 'opt/lumenos-ui', os.geteuid(), root)
            executable.chmod(0o755); executable.write_bytes(b'changed')
            with self.assertRaisesRegex(ValueError, 'size/type'):
                LAUNCH.installed_release(root / 'opt/lumenos-ui', os.geteuid(), root)

    def test_existing_app_is_not_overwritten(self):
        data, lock = artifact()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp); arc = root / 'release.tar.gz'; arc.write_bytes(data)
            PREP.prepare(lock, root, root / 'one', arc)
            with self.assertRaisesRegex(ValueError, 'overwrite'):
                PREP.prepare(lock, root, root / 'two', arc)

    def test_runtime_uid_socket_and_software_environment(self):
        uid = 1234
        ready = {'uid': uid, 'state': 'ready', 'socket': '/run/user/1234/wayland-lumenos'}
        info = SimpleNamespace(st_uid=uid, st_mode=stat.S_IFDIR | 0o700)
        env = LAUNCH.client_environment(ready, {'QT_QUICK_BACKEND': 'software', 'LIBGL_ALWAYS_SOFTWARE': '1',
                                               'LD_AUDIT':'bad','LD_DEBUG':'all','ETNA_MESA_DEBUG':'bad','DRI_PRIME':'1',
                                               'DISPLAY': ':0', 'HOME': '/home/mirror'}, uid, info)
        self.assertEqual(env['XDG_RUNTIME_DIR'], '/run/user/1234')
        self.assertEqual(env['WAYLAND_DISPLAY'], 'wayland-lumenos')
        self.assertEqual(env['QSG_RHI_BACKEND'], 'opengl')
        self.assertNotIn('QT_QUICK_BACKEND', env); self.assertNotIn('LIBGL_ALWAYS_SOFTWARE', env)
        for key in ('LD_AUDIT','LD_DEBUG','ETNA_MESA_DEBUG','DRI_PRIME'):self.assertNotIn(key,env)
        for bad in [{**ready, 'uid': 1}, {**ready, 'state': 'failed'}, {**ready, 'socket': '/run/user/1000/wayland-0'}]:
            with self.assertRaises(ValueError): LAUNCH.client_environment(bad, {}, uid, info)

    def test_client_refuses_root(self):
        with self.assertRaisesRegex(ValueError, 'unprivileged'):
            LAUNCH.client_environment({'uid': 0, 'state': 'ready'}, {}, 0)

    def test_qt_requirement_is_not_lost_in_reference_intersection(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for name, content in [('ref', 'weston\n'), ('gpu', 'weston\n'),
                                  ('ui', 'qml6-module-qtquick\n'), ('available', 'weston\n')]:
                (root / name).write_text(content)
            args = ['plan', '--reference', str(root / 'ref'), '--required', str(root / 'gpu'),
                    '--required', str(root / 'ui'), '--available', str(root / 'available'), '--output', str(root / 'output')]
            self.assertEqual(PACKAGES.main(args), 1); self.assertFalse((root / 'output').exists())
            (root / 'available').write_text('weston\nqml6-module-qtquick\n')
            self.assertEqual(PACKAGES.main(args), 0)
            self.assertIn('qml6-module-qtquick', (root / 'output').read_text())


if __name__ == '__main__':
    unittest.main()
