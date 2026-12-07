#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Native CPU-only checker; refuses ARM/binfmt and device entrypoints."""
import hashlib
import json
from pathlib import Path
import platform
import struct
import subprocess
import sys
import zlib


def expected():
    source=bytearray([0x6d]*4096)
    initial=bytes([0xa5]*4096)
    for y in range(5):
        for x in range(7):
            n=64+y*32+x*4
            source[n:n+4]=bytes((x*29+y*3,y*41+x*2,x*13+y*17,255))
    for (x,y),c in zip(((1,1),(5,1),(1,3),(5,3)),(0xff0000ff,0xff00ff00,0xffff0000,0xffffff00)):
        n=64+y*32+x*4
        source[n:n+4]=c.to_bytes(4,'little')
    result=dict(source=bytes(source),initial=initial)
    for direction in ('cw','ccw'):
        for clipped in (False,True):
            out=bytearray(initial)
            # Forward scatter of source pixels: independent of C inverse loop.
            for sy in range(1,4):
                for sx in range(1,6):
                    x,y=sx-1,sy-1
                    dx,dy=(2-y,x) if direction=='cw' else (y,4-x)
                    dx+=3;dy+=2
                    if clipped and not(2<=dx<7 and 3<=dy<6):
                        continue
                    n=80+dy*64+dx*4;m=64+sy*32+sx*4
                    out[n:n+4]=source[m:m+4]
            result[direction+('_clipped' if clipped else '')]=bytes(out)
    return result


def guarded_run(p):
    p=Path(p).resolve(strict=True)
    if p.name!='le2d-rotation-host':
        raise ValueError('only native rotation host checker can run')
    h=p.read_bytes()[:64]
    arch={'x86_64':62,'aarch64':183}.get(platform.machine())
    if arch is None or len(h)!=64 or h[:6]!=b'\x7fELF\x02\x01' or struct.unpack_from('<H',h,18)[0]!=arch:
        raise ValueError('non-native binary refused before binfmt')
    symbols=subprocess.run(['nm','-D','-u',str(p)],check=True,capture_output=True,text=True,timeout=5).stdout
    imports={line.split()[-1].split('@')[0] for line in symbols.splitlines() if line.split()}
    # Strict normal imports; sanitizer runtime adds __asan_*/__ubsan_* only.
    allowed={'__libc_start_main','__cxa_finalize','__gmon_start__','_ITM_deregisterTMCloneTable',
             '_ITM_registerTMCloneTable','printf','fprintf','memcpy','memset','memcmp','puts','stderr','__sanitizer_internal_memcpy',
             '__sanitizer_internal_memmove','__sanitizer_internal_memset'}
    if any(n not in allowed and not n.startswith(('__asan_','__ubsan_')) for n in imports):
        raise ValueError('unexpected import in CPU-only executable: '+str(imports-allowed))
    run=subprocess.run([str(p)],check=True,capture_output=True,text=True,timeout=30)
    r=json.loads(run.stdout)
    if r.get('device_execution') is not False or r.get('packet_words')!=0 or r.get('checks',0)<80000:
        raise ValueError('host-only contract failed')
    data=expected()
    for name,want in data.items():
        if bytes.fromhex(r[name+'_hex'])!=want:
            raise ValueError('full-storage mismatch: '+name)
    return dict(checks=r['checks'],device_execution=False,packet_words=0,
                full_storage_parity='PASS (C inverse vs Python forward)',
                fixtures={k:dict(bytes=len(v),sha256=hashlib.sha256(v).hexdigest(),crc32=zlib.crc32(v)) for k,v in data.items()})


if __name__=='__main__':
    try:
        print(json.dumps(guarded_run(sys.argv[1]),sort_keys=True))
    except (OSError,ValueError,subprocess.SubprocessError) as e:
        print('REFUSED: '+str(e),file=sys.stderr)
        raise SystemExit(2)
