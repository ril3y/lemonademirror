#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Native fake only, never executes ARM/device programs or binfmt."""
import json,platform,struct,subprocess,sys
from pathlib import Path
p=Path(sys.argv[1]).resolve(strict=True)
if p.name!='le2d-csc-timing-host':raise SystemExit('refuse non-fake filename before execution')
h=p.read_bytes()[:64]
if len(h)!=64 or h[:6]!=b'\x7fELF\x02\x01' or struct.unpack_from('<H',h,18)[0]!={'x86_64':62,'aarch64':183}.get(platform.machine()):raise SystemExit('refuse non-native ELF before binfmt')
r=subprocess.run(['nm','-u',str(p)],check=True,capture_output=True,text=True,timeout=5)
names={x.split()[-1].split('@')[0]for x in r.stdout.splitlines()if x.split()}
if names & {'open','open64','openat','openat64','__open_2','__open64_2','ioctl','mmap','mmap64','munmap','poll','ppoll','socket','connect','execve','execv','execl','system','popen','dlopen','dlmopen','syscall'}:raise SystemExit('refuse device/loader imports')
def run(*args):return subprocess.run([str(p),*args],check=True,capture_output=True,text=True,timeout=240).stdout
r=json.loads(run());assert r['pass']is True and r['device_execution']is False
f=json.loads(run('--fake-json'))
assert f['case']==393219 and f['completed_jobs']==f['recorded_jobs']==17
base=f['operation_result'];assert base['state']==7 and base['submit_attempts']==17 and base['pixel_match']is True
for i,s in enumerate(f['samples']):
    assert s['ordinal']==i and s['warmup']==(i==0)
    assert s['submit_to_completion_ns']==s['completion_ns']-s['start_ns']==3702000
    assert s['completion_interval_ns']==(s['completion_ns']-f['samples'][i-1]['completion_ns']if i else 0)
assert f['measured_summary']==dict(count=16,min_ns=3702000,mean_ns=3702000,max_ns=3702000)
r['clock_samples']='synthetic fake clock; not device timing'
print(json.dumps(r,sort_keys=True))
