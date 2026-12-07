#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Native fake only; refuse target/bad imports before execution/binfmt."""
import hashlib,importlib.util,json,platform,struct,subprocess,sys
from pathlib import Path
spec=importlib.util.spec_from_file_location('pinned_csc_vectors',Path(__file__).resolve().with_name('vectors.py'))
vectors=importlib.util.module_from_spec(spec);spec.loader.exec_module(vectors)
data,WORDS=vectors.data,vectors.WORDS
p=Path(sys.argv[1]).resolve(strict=True)
if p.name!='le2d-csc-rotate-host':raise SystemExit('refuse non-fake filename before execution')
h=p.read_bytes()[:64]
if len(h)!=64 or h[:6]!=b'\x7fELF\x02\x01' or struct.unpack_from('<H',h,18)[0]!={'x86_64':62,'aarch64':183}.get(platform.machine()):raise SystemExit('refuse non-native ELF before binfmt')
r=subprocess.run(['nm','-u',str(p)],check=True,capture_output=True,text=True,timeout=5)
names={x.split()[-1].split('@')[0]for x in r.stdout.splitlines()if x.split()}
if names & {'open','open64','openat','openat64','__open_2','__open64_2','ioctl','mmap','mmap64','munmap','poll','ppoll','socket','connect','execve','execv','execl','system','popen','dlopen','dlmopen','syscall'}:raise SystemExit('refuse device/loader imports')
def run(*args):return subprocess.run([str(p),*args],check=True,capture_output=True,text=True,timeout=30).stdout
r=json.loads(run());assert r['pass']is True and r['device_execution']is False
f=json.loads(run('--fixture-json'));src,dst=data()
assert f['words']==WORDS and bytes.fromhex(f['source_hex'])==src and bytes.fromhex(f['target_hex'])==dst
assert hashlib.sha256(src).hexdigest()=='ae8307ca19a3148e4632255d363b42ff9da49b67af9ecfc23d20401124201073'
assert hashlib.sha256(dst).hexdigest()=='4359a6845f4c03f6bd2e4c9b6532d9dc21ccb6cd75e44f23eeb336b0d35cfac8'
f=json.loads(run('--fake-json'))
assert f['case']==393217 and f['state']==7 and f['error']==f['cleanup_error']==0 and f['pixel_match']is True
assert f['fence_checked']is True and f['fence_status']==1 and f['bytes_compared']==8192
assert bytes.fromhex(f['actual_source_hex'])==src and bytes.fromhex(f['actual_target_hex'])==dst
r['packet_words']=len(WORDS);r['full_C_Python_byte_parity']=True;r['hardware_CSC_qualified']=False
print(json.dumps(r,sort_keys=True))
