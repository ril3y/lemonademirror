#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Native core-only caps test; no target ELF or codec/plugin execution."""
from pathlib import Path
import json,platform,re,struct,subprocess,sys
p=Path(sys.argv[1]).resolve(strict=True)
if p.name!='le2d-caps-host':raise SystemExit('refuse non-caps-host filename')
b=p.read_bytes()[:64]
if len(b)!=64 or b[:6]!=b'\x7fELF\x02\x01' or struct.unpack_from('<H',b,18)[0]!={'x86_64':62,'aarch64':183}.get(platform.machine()):
    raise SystemExit('refuse non-native ELF before binfmt')
names={x.split()[-1].split('@')[0] for x in subprocess.check_output(['nm','-u',str(p)],text=True,timeout=5).splitlines() if x.split()}
deny={'open','open64','openat','ioctl','mmap','munmap','poll','socket','connect','fork','vfork','system','popen','syscall','dlopen','dlmopen'}
if names&deny or any(x.startswith(('exec','gst_element_','gst_device_','gst_plugin_load','gst_app_')) for x in names):
    raise SystemExit('refuse device/element/plugin-loader imports')
s=Path(__file__).with_name('gst_producer.c').read_text()
caps=re.findall(r'caps=gst_caps_from_string\("(video/x-raw[^"\n]+)"\);',s)
assert len(caps)==1
r=subprocess.run([str(p),caps[0]],env={'PATH':'/usr/bin:/bin','LANG':'C','LC_ALL':'C'},capture_output=True,text=True,timeout=10,check=True)
result=json.loads(r.stdout);assert result['pass'] and result['device_execution'] is False and result['external_plugins_loaded'] is False
result['production_request_literal_tested']=caps[0]
print(json.dumps(result,sort_keys=True))
