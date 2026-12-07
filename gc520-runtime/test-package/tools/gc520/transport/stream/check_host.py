#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
from pathlib import Path
import json,platform,struct,subprocess,sys
p=Path(sys.argv[1]).resolve(strict=True)
if p.name!='le2d-stream-host':raise SystemExit('refuse non-fake filename')
b=p.read_bytes()[:64]
if len(b)!=64 or b[:6]!=b'\x7fELF\x02\x01' or struct.unpack_from('<H',b,18)[0]!={'x86_64':62,'aarch64':183}.get(platform.machine()):
    raise SystemExit('refuse non-native ELF before binfmt')
n={x.split()[-1].split('@')[0] for x in subprocess.check_output(['nm','-u',str(p)],text=True,timeout=5).splitlines() if x.split()}
if n&{'open','open64','openat','ioctl','mmap','munmap','poll','socket','connect','system','popen','syscall','dlopen'} or any(x.startswith(('exec','gst_')) for x in n):
    raise SystemExit('refuse device/loader/codec imports')
r=json.loads(subprocess.check_output([str(p)],timeout=30));assert r['pass'] and r['device_execution'] is False
print(json.dumps(r,sort_keys=True))
