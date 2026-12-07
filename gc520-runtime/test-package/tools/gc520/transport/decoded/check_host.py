#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Guard before binfmt/device execution; native fake and CPU fixtures only."""
import hashlib,importlib.util,json,platform,struct,subprocess,sys
from pathlib import Path
p=Path(sys.argv[1]).resolve(strict=True)
if p.name!='le2d-decoded-host':raise SystemExit('refuse non-fake filename before execution')
h=p.read_bytes()[:64]
if len(h)!=64 or h[:6]!=b'\x7fELF\x02\x01' or struct.unpack_from('<H',h,18)[0]!={'x86_64':62,'aarch64':183}.get(platform.machine()):raise SystemExit('refuse non-native ELF before binfmt')
r=subprocess.run(['nm','-u',str(p)],check=True,capture_output=True,text=True,timeout=5)
names={x.split()[-1].split('@')[0]for x in r.stdout.splitlines()if x.split()}
if names & {'open','open64','openat','openat64','__open_2','__open64_2','ioctl','mmap','mmap64','munmap','poll','ppoll','socket','connect','execve','execv','execl','system','popen','dlopen','dlmopen','syscall'}:raise SystemExit('refuse device/loader imports')
def run(*args):return subprocess.run([str(p),*args],check=True,capture_output=True,timeout=180).stdout
result=json.loads(run());assert result['pass'] is True and result['device_execution'] is False
print(json.dumps(result,sort_keys=True))
