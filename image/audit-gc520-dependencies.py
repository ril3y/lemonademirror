#!/usr/bin/env python3
"""GC520 staged bytes + static dependency/version audit, never target execution."""
import argparse, hashlib, importlib.util, json, os, re, shutil, subprocess
from pathlib import Path
REPO=Path(__file__).resolve().parents[1]
def load(name,relative):
 s=importlib.util.spec_from_file_location(name,REPO/relative);m=importlib.util.module_from_spec(s);s.loader.exec_module(m);return m
P=load('gc520_audit_policy','image/prepare-gc520.py');M=load('gc520_generic_audit','image/audit-mesa-dependencies.py')
PLUGINS=('usr/lib/aarch64-linux-gnu/gstreamer-1.0/libgstvideoparsersbad.so','usr/lib/aarch64-linux-gnu/gstreamer-1.0/libgstv4l2codecs.so')
def read_elf(path):
 b=P.regular(path,64*1024**2)
 if b[:6]!=b'\x7fELF\x02\x01' or int.from_bytes(b[18:20],'little')!=183 or int.from_bytes(b[16:18],'little') not in (2,3):raise ValueError('dependency ELF ABI')
 text=subprocess.run([shutil.which('readelf') or 'readelf','-W','-d','-V',str(path)],capture_output=True,text=True,check=True,timeout=30,env={'PATH':os.defpath,'LC_ALL':'C'}).stdout
 if re.search(r'\((RPATH|RUNPATH)\)',text):raise ValueError('unsupported RPATH/RUNPATH')
 definitions,needs=M.parse_versions(text)
 return {'needed':re.findall(r'\(NEEDED\).*?\[([^\]]+)\]',text),'definitions':definitions,'requires':needs,'bytes':len(b),'sha256':hashlib.sha256(b).hexdigest()}
def audit(root,receipt,owner=0):
 root=Path(root).resolve(strict=True);P.validate_root(root,receipt,owner=owner)
 seeds=[M.PROFILE.image_path(root,P.PREFIX+'/'+n) for n in P.ELFS]
 seeds += [M.PROFILE.image_path(root,p) for p in (*PLUGINS,'lib/ld-linux-aarch64.so.1')]
 report=M.audit_graph(root,seeds,P.PREFIX,reader=read_elf)
 report.update(gc520_receipt_sha256=P.digest(receipt),manual_plugin_seeds=list(PLUGINS),interpreter_seed='lib/ld-linux-aarch64.so.1')
 validate_report(report,receipt)
 return report

def validate_report(report,receipt):
 P.validate_receipt(receipt)
 if report.get('gc520_receipt_sha256')!=P.digest(receipt) or report.get('status')!='static-dependency-version-pass' or report.get('schema')!=1 or report.get('manual_plugin_seeds')!=list(PLUGINS) or report.get('interpreter_seed')!='lib/ld-linux-aarch64.so.1':raise ValueError('GC520 audit identity/seeds')
 for key in ('target_ELF_executed','DRM_or_GPU_opened','dynamic_symbol_resolution_checked','loader_cache_and_hwcaps_modeled'):
  if report.get(key) is not False:raise ValueError('GC520 audit overclaims scope')
 objects=report.get('objects');seen={}
 if not isinstance(objects,list) or not 6<=len(objects)<=128:raise ValueError('GC520 audit object bound')
 for x in objects:
  name=x.get('path','')
  if not name or Path(name).is_absolute() or '..' in Path(name).parts or name in seen or type(x.get('bytes')) is not int or x['bytes']<=0 or not re.fullmatch('[0-9a-f]{64}',x.get('sha256','')):raise ValueError('GC520 audit object metadata')
  if not isinstance(x.get('providers'),dict) or not isinstance(x.get('required_versions'),dict):raise ValueError('GC520 audit graph metadata')
  if any(n not in x['providers'] or not isinstance(v,list) or any(not isinstance(z,str) or not z for z in v) for n,v in x['required_versions'].items()):raise ValueError('GC520 audit version providers')
  seen[name]=x
 for x in objects:
  if any('/' in n or p not in seen for n,p in x['providers'].items()):raise ValueError('GC520 audit dangling dependency')
 for name in P.ELFS:
  x=seen.get(P.PREFIX+'/'+name);v=receipt['files'][name]
  if not x or any(x[k]!=v[k] for k in ('bytes','sha256')):raise ValueError('GC520 audit seed bytes differ')
 if not all(p in seen for p in PLUGINS):raise ValueError('GC520 manual plugin missing')
 if not any(p in seen for p in ('lib/ld-linux-aarch64.so.1','usr/lib/ld-linux-aarch64.so.1','lib/aarch64-linux-gnu/ld-linux-aarch64.so.1','usr/lib/aarch64-linux-gnu/ld-linux-aarch64.so.1')):raise ValueError('GC520 interpreter missing')
 return report

def validate_root_report(root,receipt,report):
 validate_report(report,receipt)
 if audit(root,receipt)!=report:raise ValueError('GC520 audit does not match staged bytes/graph')
 return report
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--root',type=Path,required=True);p.add_argument('--receipt',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
 try:r=json.loads(a.receipt.read_text());result=audit(a.root,r);a.report.write_text(json.dumps(result,sort_keys=True,indent=2)+'\n')
 except (ValueError,OSError,KeyError,TypeError,subprocess.SubprocessError) as e:raise SystemExit('GC520 STATIC AUDIT REFUSED: '+str(e))
