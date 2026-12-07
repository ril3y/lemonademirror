#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
from pathlib import Path
import json,platform,struct,subprocess,sys
p=Path(sys.argv[1]).resolve(strict=True)
if p.name!='le2d-mxsfb-host':raise SystemExit('refuse non-fake filename')
b=p.read_bytes()[:64]
if len(b)!=64 or b[:6]!=b'\x7fELF\x02\x01' or struct.unpack_from('<H',b,18)[0]!={'x86_64':62,'aarch64':183}.get(platform.machine()):
    raise SystemExit('refuse non-native ELF before binfmt')
n={x.split()[-1].split('@')[0] for x in subprocess.check_output(['nm','-u',str(p)],text=True,timeout=5).splitlines() if x.split()}
if n&{'open','open64','openat','ioctl','mmap','munmap','poll','socket','connect','system','popen','syscall','dlopen'} or any(x.startswith(('exec','gst_')) for x in n):
    raise SystemExit('refuse device/loader/codec imports')
r=json.loads(subprocess.check_output([str(p)],timeout=180));assert r['pass'] and r['device_execution'] is False
import hashlib
reference=subprocess.check_output([str(p),'--target-reference'],timeout=60)
assert len(reference)==8302592 and hashlib.sha256(reference).hexdigest()=='eff49bf0d0cc7f08e54047729ca2349f15a7b9121c557c978f140dbe07f9298a'
fake=json.loads(subprocess.check_output([str(p),'--fake-json'],timeout=60))
assert fake['synthetic'] is True and fake['state']==7 and fake['error']==fake['cleanup_error']==0 and fake['owner_readback'] is True
assert fake['views'][0]['crc32']==769486069 and fake['views'][1]['crc32']==1748131220 and fake['bytes_compared']==16601088
assert fake['allocation']['logical_size']==8302080 and fake['fd_bytes']==8302592 and fake['source_allocations']==fake['owner_allocations']==fake['prime_exports']==fake['prime_imports']==1
assert fake['scanout'] is False and fake['display_control_requested'] is False and fake['framebuffer_created'] is False and fake['target_importer_mapped'] is False
r['full_C_target_vs_frozen_Python_bytes']=True
r['C_serializer_fake_primary_fields']=True
print(json.dumps(r,sort_keys=True))
