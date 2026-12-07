#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
from pathlib import Path
import json,platform,struct,subprocess,sys
p=Path(sys.argv[1]).resolve(strict=True)
if p.name!='le2d-cadence-ring-host':raise SystemExit('refuse non-fake filename')
b=p.read_bytes()[:64]
if len(b)!=64 or b[:6]!=b'\x7fELF\x02\x01' or struct.unpack_from('<H',b,18)[0]!={'x86_64':62,'aarch64':183}.get(platform.machine()):
    raise SystemExit('refuse non-native ELF before binfmt')
n={x.split()[-1].split('@')[0] for x in subprocess.check_output(['nm','-u',str(p)],text=True,timeout=5).splitlines() if x.split()}
if n&{'open','open64','openat','ioctl','mmap','munmap','poll','socket','connect','system','popen','syscall','dlopen'} or any(x.startswith(('exec','gst_')) for x in n):
    raise SystemExit('refuse device/loader/codec imports')
fixture=Path(sys.argv[2]).resolve(strict=True)
import hashlib,stat
st=fixture.stat()
if not stat.S_ISREG(st.st_mode) or st.st_size!=3110400 or hashlib.sha256(fixture.read_bytes()).hexdigest()!='cc6974a34c026fc41b80333a47be8fe119ae24399482f447fff0ca426fec7d6b':raise SystemExit('refuse changed frozen NV12 fixture')
with fixture.open('rb') as inp:r=json.loads(subprocess.check_output([str(p)],stdin=inp,timeout=180))
assert r['pass'] and r['GPU_execution'] is False and r['Wayland_connection'] is False
print(json.dumps(r,sort_keys=True))
