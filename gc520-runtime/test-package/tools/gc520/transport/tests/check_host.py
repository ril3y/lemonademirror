#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Only runs the native fake-device checker; never a device/ARM executable."""
import json
import hashlib
import zlib
from pathlib import Path
import platform
import struct
import subprocess
import sys
from fixtures import fixtures
from matrix_vectors import matrix_vectors
from rotation_vectors import vectors as rotation_vectors, WORDS as ROTATION_WORDS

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
    for mode in ('mismatch', 'quarantine', 'fini-error'):
        run = subprocess.run([str(p), '--diagnostic-json-'+mode], check=True,
                             capture_output=True, text=True, timeout=15)
        diag = json.loads(run.stdout)
        if mode == 'quarantine':
            assert diag['state'] == 9 and not diag['comparison_failed']
            assert diag['target_match'] is None and diag['source_match'] is None
            assert diag['actual_target_hex'] is None and diag['actual_source_hex'] is None
            assert diag['target_capture_bytes'] == diag['source_capture_bytes'] == 0
            continue
        assert diag['state'] == 8 and diag['error'] == -74 and diag['cleanup_error'] == 0
        assert diag['fence_checked'] and diag['fence_status'] == 1
        assert diag['source_match'] is True
        if mode == 'fini-error':
            assert diag['target_match'] is True and not diag['comparison_failed']
            assert diag['readback_fini_error'] == -74
        else:
            assert diag['target_match'] is False and diag['comparison_failed']
            assert not diag['readback_fini_error']
        target = bytearray.fromhex(diag['actual_target_hex'])
        source = bytes.fromhex(diag['actual_source_hex'])
        assert len(target) == len(source) == diag['target_capture_bytes'] == diag['source_capture_bytes'] == 4096
        assert zlib.crc32(target) == diag['target_crc32'] and zlib.crc32(source) == diag['source_crc32']
        assert target[0] == (0xa4 if mode == 'mismatch' else 0xa5)
        if mode == 'mismatch':
            target[0] ^= 1  # the fake's known single guard corruption
        assert hashlib.sha256(target).hexdigest() == fixtures()[2]['expected_sha256']
        assert hashlib.sha256(source).hexdigest() == fixtures()[2]['source_sha256']
    result['diagnostic_json_roundtrip'] = 'pass (fake only)'
    # Same guarded native ELF; pure fixture encoder branch, no device backend.
    for alpha,flag,case in ((False,'--matrix-fixture-json',0x10003),(True,'--alpha-matrix-fixture-json',0x10004)):
        run = subprocess.run([str(p),flag], check=True, capture_output=True,text=True,timeout=15)
        matrix=json.loads(run.stdout)
        assert matrix['scope']=='HOST_FIXTURE_ONLY_NO_GPU' and matrix['case']==case
        for name,data in matrix_vectors(alpha).items():
            assert bytes.fromhex(matrix[name+'_hex'])==data
        assert len(matrix['words'])==82
    result['matrix_full_byte_parity']='pass (both matrices; independent Python, host only)'
    run=subprocess.run([str(p),'--prime-json'],check=True,capture_output=True,text=True,timeout=15)
    prime=json.loads(run.stdout)
    assert prime['case']==0x20002 and prime['prime_scope']=='same-device-cross-client-source'
    assert prime['prime_exports']==prime['prime_imports']==prime['producer_initialized']==1
    assert prime['state']==7 and prime['pixel_match'] is True and not prime['error'] and not prime['cleanup_error']
    assert prime['fence_checked'] is True and prime['fence_status']==1
    assert prime['bytes_compared']==8192 and prime['source_crc32']==2044969099 and prime['target_crc32']==442182194
    for role in ('source','target'):
        data=bytes.fromhex(prime['actual_'+role+'_hex'])
        key='source_sha256'if role=='source'else'expected_sha256'
        assert hashlib.sha256(data).hexdigest()==fixtures()[1][key]
    result['prime_json_roundtrip']='pass (fake cross-client only)'
    run=subprocess.run([str(p),'--prime-destination-json'],check=True,capture_output=True,text=True,timeout=15)
    dest=json.loads(run.stdout)
    assert dest['case']==0x20003 and dest['prime_scope']=='same-device-cross-client-destination'
    assert dest['state']==7 and dest['pixel_match'] is True and not dest['error'] and not dest['cleanup_error']
    assert dest['prime_exports']==dest['prime_imports']==dest['producer_initialized']==1
    assert dest['bytes_compared']==8192 and dest['producer_readback_bytes']==4096 and dest['aggregate_readback_bytes']==12288
    assert dest['producer_match'] is True and not dest['producer_fini_error'] and dest['producer_crc32']==442182194
    assert dest['fence_checked'] is True and dest['fence_status']==1
    assert dest['source_crc32']==2044969099 and dest['target_crc32']==442182194
    for role in ('source','target','producer'):
        key='source_sha256'if role=='source'else'expected_sha256'
        h=dest['producer_actual_hex']if role=='producer'else dest['actual_'+role+'_hex']
        data=bytes.fromhex(h)
        assert len(data)==4096 and hashlib.sha256(data).hexdigest()==fixtures()[1][key]
    result['prime_destination_json_roundtrip']='pass (fake exporter and importer views)'
    run=subprocess.run([str(p),'--foreign-json'],check=True,capture_output=True,text=True,timeout=15)
    foreign=json.loads(run.stdout)
    assert foreign['case']==0x30002 and foreign['prime_scope']=='foreign-v4l2-unqueued-source'
    assert foreign['state']==7 and foreign['pixel_match'] is True and not foreign['error'] and not foreign['cleanup_error']
    assert foreign['fence_checked'] is True and foreign['fence_status']==1
    assert foreign['prime_exports']==foreign['prime_imports']==foreign['producer_initialized']==1
    assert foreign['foreign_allocator']=='hantro-v4l2-vb2-dma-contig' and foreign['decoder_started'] is False
    assert foreign['allocation_width']==foreign['allocation_height']==foreign['allocation_pitch']==64
    assert foreign['allocation_sizeimage']==7200 and foreign['allocation_plane_bytes']==7200 and foreign['allocation_buffers']==1
    assert foreign['arena_format']=='AR24' and foreign['arena_bytes']==4096
    assert foreign['foreign_write_start']==foreign['foreign_write_end']==foreign['foreign_read_start']==foreign['foreign_read_end']==1
    assert foreign['foreign_sync_error']==0 and foreign['source_crc32']==2044969099 and foreign['target_crc32']==442182194
    for role in ('source','target'):
        key='source_sha256'if role=='source'else'expected_sha256'
        data=bytes.fromhex(foreign['actual_'+role+'_hex'])
        assert len(data)==4096 and hashlib.sha256(data).hexdigest()==fixtures()[1][key]
    assert foreign['foreign_stage']==11 and foreign['format_attempts'][1]==dict(type=9,width=64,height=64,fourcc=0x3231564e,field=1,planes=1,pitch=64,sizeimage=7200,error=0)
    result['foreign_json_roundtrip']='pass (fake unqueued V4L2 allocator only)'
    run=subprocess.run([str(p),'--rotation-fixture-json'],check=True,capture_output=True,text=True,timeout=15)
    rotated=json.loads(run.stdout)
    assert rotated['scope']=='HOST_FIXTURE_ONLY_NO_GPU' and rotated['case']==0x40001
    for role in ('source','initial','expected'):
        assert bytes.fromhex(rotated[role+'_hex'])==rotation_vectors()[role]
    assert rotated['words']==ROTATION_WORDS
    run=subprocess.run([str(p),'--rotation-json'],check=True,capture_output=True,text=True,timeout=15)
    diag=json.loads(run.stdout)
    assert diag['case']==0x40001 and diag['state']==7 and diag['pixel_match'] is True
    assert diag['fence_checked'] is True and diag['fence_status']==1 and not diag['error'] and not diag['cleanup_error']
    assert diag['bytes_compared']==8192 and diag['scanout'] is False and diag['gpu_qualified'] is False
    for role in ('source','target'):
        want=rotation_vectors()['source'if role=='source'else'expected']
        assert bytes.fromhex(diag['actual_'+role+'_hex'])==want
        assert diag[role+'_crc32']==zlib.crc32(want)
    assert rotation_vectors()['expected']!=rotation_vectors()['clockwise']
    result['rotation_host_parity']='PASS fixed94words + full-source/target (fake only; hardware hypothesis)'
    print(json.dumps(result, sort_keys=True))

if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError) as e:
        print(f'REFUSED: {e}', file=sys.stderr)
        raise SystemExit(2)
