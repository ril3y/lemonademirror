#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Guard before binfmt/device execution; native fake and CPU fixtures only."""
import hashlib,importlib.util,json,platform,struct,subprocess,sys
from pathlib import Path
spec=importlib.util.spec_from_file_location('fixed_panel_vectors',Path(__file__).resolve().with_name('vectors.py'))
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m);WORDS,data=m.WORDS,m.data
p=Path(sys.argv[1]).resolve(strict=True)
if p.name!='le2d-csc-panel-host':raise SystemExit('refuse non-fake filename before execution')
h=p.read_bytes()[:64]
if len(h)!=64 or h[:6]!=b'\x7fELF\x02\x01' or struct.unpack_from('<H',h,18)[0]!={'x86_64':62,'aarch64':183}.get(platform.machine()):raise SystemExit('refuse non-native ELF before binfmt')
r=subprocess.run(['nm','-u',str(p)],check=True,capture_output=True,text=True,timeout=5)
names={x.split()[-1].split('@')[0]for x in r.stdout.splitlines()if x.split()}
if names & {'open','open64','openat','openat64','__open_2','__open64_2','ioctl','mmap','mmap64','munmap','poll','ppoll','socket','connect','execve','execv','execl','system','popen','dlopen','dlmopen','syscall'}:raise SystemExit('refuse device/loader imports')
def run(*args):return subprocess.run([str(p),*args],check=True,capture_output=True,timeout=180).stdout
result=json.loads(run());assert result['pass'] is True and result['device_execution'] is False
assert json.loads(run('--words-json'))==WORDS
src,dst=data()
assert run('--source-bytes')==src
assert run('--expected-bytes')==dst
fake=json.loads(run('--fake-json'))
assert fake['state']==7 and fake['error']==fake['cleanup_error']==0 and fake['pixel_match'] is True
assert fake['fence_checked'] is True and fake['fence_status']==1 and fake['submit_attempts']==1
assert fake['bytes_compared']==16596992 and fake['requested_allocation_bytes_each']==8298496 and fake['allocated_bos']==fake['mapped_bos']==2
assert fake['views'][0]['crc32']==3052559025 and fake['views'][1]['crc32']==1748131220
result['full_Python_forward_vs_C_byte_parity']=True
result['packet_words']=len(WORDS)
result['source_sha256']=hashlib.sha256(src).hexdigest();result['expected_sha256']=hashlib.sha256(dst).hexdigest()
print(json.dumps(result,sort_keys=True))
