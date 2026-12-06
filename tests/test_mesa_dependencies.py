"""Static parser/search fixtures, no chroot/ldd/ARM/device execution."""
import importlib.util
import copy
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('mesa_dependency_audit', ROOT / 'image/audit-mesa-dependencies.py')
AUDIT = importlib.util.module_from_spec(spec)
spec.loader.exec_module(AUDIT)


class Dependencies(unittest.TestCase):
    def test_versions_are_assigned_to_each_provider_not_global_maximum(self):
        text = '''Version definition section '.gnu.version_d' contains 1 entry:
  Name: GLIBCXX_3.4.33 Flags: none
Version needs section '.gnu.version_r' contains 2 entries:
  File: libc.so.6 Cnt: 1
  Name: GLIBC_2.38 Flags: none
  File: libm.so.6 Cnt: 1
  Name: GLIBC_2.29 Flags: none
'''
        defs, needs = AUDIT.parse_versions(text)
        self.assertEqual(defs, {'GLIBCXX_3.4.33'})
        self.assertEqual(needs, {'libc.so.6': {'GLIBC_2.38'}, 'libm.so.6': {'GLIBC_2.29'}})

    def test_no_host_fallback_and_absolute_symlinks_stay_in_image(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            with self.assertRaisesRegex(ValueError, 'absent'):
                AUDIT.resolve_needed(root, 'libc.so.6', 'opt/private')
            (root / 'usr/lib/aarch64-linux-gnu').mkdir(parents=True)
            lib = root / 'usr/lib/aarch64-linux-gnu/libc.so.6'
            lib.write_bytes(b'fixture')
            (root / 'lib').symlink_to('/usr/lib')
            self.assertEqual(AUDIT.resolve_needed(root, 'libc.so.6', 'opt/private'), lib)

    def test_missing_version_fails_even_if_provider_has_later_named_version(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            consumer = root / 'seed'; consumer.write_bytes(b'fixture')
            provider = root / 'usr/lib/aarch64-linux-gnu/libstdc++.so.6'
            provider.parent.mkdir(parents=True); provider.write_bytes(b'fixture')
            def reader(path):
                return {'needed': ['libstdc++.so.6'] if path == consumer else [],
                        'requires': {'libstdc++.so.6': {'GLIBCXX_3.4.29'}} if path == consumer else {},
                        'definitions': set() if path == consumer else {'GLIBCXX_3.4.33'},
                        'bytes': 7, 'sha256': '0' * 64}
            with self.assertRaisesRegex(ValueError, 'GLIBCXX_3.4.29'):
                AUDIT.audit_graph(root, [consumer], 'opt/private', reader)

    def test_wrong_architecture_refused_before_host_readelf(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / 'not-elf'; path.write_bytes(bytes(64))
            with self.assertRaisesRegex(ValueError, 'AArch64'):
                AUDIT.read_elf(path)

    def test_receipt_scope_seed_bytes_and_provider_binding_cannot_be_dropped(self):
        receipt={'prefix':'/opt/private','files':{n:{'bytes':64,'sha256':'a'*64} for n in AUDIT.PREP.LIBRARIES}}
        report={'schema':1,'status':'static-dependency-version-pass','target_ELF_executed':False,
                'DRM_or_GPU_opened':False,'dynamic_symbol_resolution_checked':False,
                'loader_cache_and_hwcaps_modeled':False,'mesa_receipt_sha256':AUDIT.receipt_digest(receipt),
                'objects':[{'path':'opt/private/'+n,**r,'providers':{},'required_versions':{}}
                           for n,r in receipt['files'].items()]}
        AUDIT.validate_report(report,receipt)
        for change in ('runtime','cache','receipt','seed','provider','duplicate'):
            bad=copy.deepcopy(report)
            if change=='runtime':bad['dynamic_symbol_resolution_checked']=True
            if change=='cache':bad['loader_cache_and_hwcaps_modeled']=True
            if change=='receipt':bad['mesa_receipt_sha256']='0'*64
            if change=='seed':bad['objects'][0]['sha256']='0'*64
            if change=='provider':bad['objects'][0]['providers']={'libc.so.6':'missing'}
            if change=='duplicate':bad['objects'].append(bad['objects'][0])
            with self.subTest(change=change),self.assertRaises(ValueError):AUDIT.validate_report(bad,receipt)

    def test_audit_uses_current_approved_receipt_policy_before_inspecting_seeds(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d);prefix=root/'opt/lumenos/mesa/26.3.1-nv12-r1';prefix.mkdir(parents=True)
            (prefix/'component.json').write_text(json.dumps({'id':'old'}))
            with patch.object(AUDIT.PREP,'validate_receipt',side_effect=ValueError('approved identity'))as check:
                with self.assertRaisesRegex(ValueError,'approved identity'):AUDIT.audit(root)
                check.assert_called_once()


if __name__ == '__main__':
    unittest.main()
