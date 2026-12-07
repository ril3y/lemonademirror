#!/usr/bin/env python3
"""Deterministic compile-only product build; only guarded pure host fakes execute."""
import argparse, hashlib, importlib.util, json, os, platform, shlex, shutil, subprocess, tarfile
from pathlib import Path
REPO=Path(__file__).resolve().parents[1];SRC=REPO/'gc520-runtime'
spec=importlib.util.spec_from_file_location('gc520_policy',REPO/'image/prepare-gc520.py');P=importlib.util.module_from_spec(spec);spec.loader.exec_module(P)
def sdk_check(sdk):
 lock=json.loads(P.regular(REPO/'build/locks/gc520-sdk.json'));r=json.loads(P.regular(sdk/'sdk.json',4*1024**2))
 if r.get('lock_sha256')!=hashlib.sha256(P.regular(REPO/'build/locks/gc520-sdk.json')).hexdigest() or r.get('packages')!=lock['packages'] or r.get('target_ELF_executed') is not False or r.get('maintainer_scripts_executed') is not False:raise ValueError('SDK receipt identity')
 files=r['files']
 if len(files)!=lock['files_count'] or P.digest(files)!=lock['files_sha256']:raise ValueError('SDK manifest fingerprint')
 actual={str(p.relative_to(sdk)) for p in sdk.rglob('*') if p.is_symlink() or p.is_file()}-{'sdk.json'}
 if actual!=files.keys():raise ValueError('SDK extra/missing files')
 for name,x in files.items():
  p=sdk/name
  if Path(name).is_absolute() or '..' in Path(name).parts:raise ValueError('SDK unsafe path')
  if 'symlink' in x:
   if not p.is_symlink() or os.readlink(p)!=x['symlink']:raise ValueError('SDK symlink differs')
   resolved=p.resolve(strict=False)
   if not resolved.is_relative_to(sdk):raise ValueError('SDK link outside sysroot')
  else:
   b=P.regular(p,128*1024**2)
   if len(b)!=x['bytes'] or hashlib.sha256(b).hexdigest()!=x['sha256']:raise ValueError('SDK bytes differ: '+name)
 return lock

def run(args,env,cwd=SRC):
 a=subprocess.run([str(x) for x in args],env=env,cwd=cwd,check=True,capture_output=True,text=True,timeout=240)
 return a.stdout

def build(sdk,out):
 sdk=Path(sdk).resolve(strict=True);out=Path(out).resolve();lock=sdk_check(sdk)
 if out.exists() or out==Path('/'):raise ValueError('fresh output directory required')
 # Source hash is computed before output creation; builder output is never input.
 sources=P.source_files();out.mkdir(parents=True);work=out/'work';work.mkdir()
 env={'PATH':'/usr/bin:/bin','LANG':'C','LC_ALL':'C','TZ':'UTC','SOURCE_DATE_EPOCH':str(lock['source_date_epoch']),'PKG_CONFIG_PATH':''}
 logs=[]
 for flavor,flags in [('host','-O2 -g'),('sanitize','-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie')]:
  e=dict(env,ASAN_OPTIONS='detect_leaks=0:abort_on_error=1',UBSAN_OPTIONS='halt_on_error=1')
  logs.append(run(['make','check','CC=cc','BUILD='+str(work/flavor),'CFLAGS='+flags,'LDFLAGS='+('-fsanitize=address,undefined -no-pie' if flavor=='sanitize' else '')],e))
 host={'x86_64':('amd64',62),'aarch64':('arm64',183)}.get(platform.machine())
 if not host:raise ValueError('unsupported host scanner ISA')
 scanner=sdk/('sysroot-'+host[0])/'usr/bin/wayland-scanner';b=P.regular(scanner)
 if b[:6]!=b'\x7fELF\x02\x01' or int.from_bytes(b[18:20],'little')!=host[1]:raise ValueError('non-native scanner')
 # Player callback tests compile against the verified host headers, but link
 # only mock IPC symbols. Neither Wayland nor GStreamer libraries are loaded.
 hs=sdk/('sysroot-'+host[0]);ht={'amd64':'x86_64-linux-gnu','arm64':'aarch64-linux-gnu'}[host[0]]
 he=dict(env,PKG_CONFIG_SYSROOT_DIR=str(hs),PKG_CONFIG_LIBDIR=str(hs/'usr/lib'/ht/'pkgconfig')+':'+str(hs/'usr/share/pkgconfig'))
 hcf=shlex.split(run(['pkg-config','--cflags','gstreamer-app-1.0','wayland-client'],he))
 hcf=[v for x in hcf for v in (['-isystem',x[2:]] if x.startswith('-I') else [x])]
 for flavor,flags,link in [('player-host','-O2 -g -ffunction-sections -fdata-sections',''),('player-sanitize','-O1 -g -ffunction-sections -fdata-sections -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie','-fsanitize=address,undefined -no-pie')]:
  logs.append(run(['make','player-check','CC=cc','BUILD='+str(work/flavor),'SCANNER='+str(scanner),'GST_CFLAGS='+shlex.join(hcf),'CFLAGS='+flags,'LDFLAGS='+link],dict(he,ASAN_OPTIONS='detect_leaks=0:abort_on_error=1',UBSAN_OPTIONS='halt_on_error=1')))
 sysroot=sdk/'sysroot-arm64';triple='aarch64-linux-gnu'
 env.update(PKG_CONFIG_SYSROOT_DIR=str(sysroot),PKG_CONFIG_LIBDIR=str(sysroot/'usr/lib'/triple/'pkgconfig')+':'+str(sysroot/'usr/share/pkgconfig'))
 pkgs=['gstreamer-app-1.0','gstreamer-video-1.0','gstreamer-allocators-1.0','wayland-client']
 cf=shlex.split(run(['pkg-config','--cflags',*pkgs],env));cf=[v for x in cf for v in (['-isystem',x[2:]] if x.startswith('-I') else [x])]
 libs=shlex.split(run(['pkg-config','--libs',*pkgs],env))+['-Wl,-rpath-link,'+str(sysroot/'usr/lib'/triple)]
 flags=['-O2','-g','-std=c11','-Wall','-Wextra','-Werror','-Wpedantic','-Wconversion','-Wshadow','-Wstrict-prototypes','-Wmissing-prototypes','-fPIC','-fvisibility=hidden','-ffunction-sections','-fdata-sections', '-ffile-prefix-map='+str(SRC)+'=/usr/src/lumenos/gc520','-ffile-prefix-map='+str(out)+'=/build/gc520','-ffile-prefix-map='+str(sdk)+'=/sdk/gc520']
 logs.append(run(['make','-j2','product','CC=aarch64-linux-gnu-gcc','BUILD='+str(work/'arm64'),'SCANNER='+str(scanner),'CFLAGS='+shlex.join(flags),'GST_CFLAGS='+shlex.join(cf),'GST_LIBS='+shlex.join(libs)],env))
 for name,mode in P.FILES.items():
  target=out/'prefix'/name;target.parent.mkdir(parents=True,exist_ok=True)
  if name in P.ELFS:
   shutil.copyfile(work/'arm64'/Path(name).name,target);run(['aarch64-linux-gnu-strip','--strip-unneeded',target],env)
   text=run(['readelf','-W','-d','-l',target],env)
   if '(RPATH)' in text or '(RUNPATH)' in text:raise ValueError('product RPATH')
   if name.startswith('bin/') and ('INTERP' in text or '(NEEDED)' in text):raise ValueError('launcher must be static')
   if name.startswith('libexec/') and '/lib/ld-linux-aarch64.so.1' not in text:raise ValueError('player interpreter')
   if any(x in target.read_bytes() for x in (b'expected-target',b'fixture/',b'pixel_match',b'source_crc32',b'cc6974a3',b'lt_reference',b'lp_byte')):raise ValueError('diagnostic residue')
  else:target.write_bytes(P.regular(SRC/P.STATIC[name]))
  target.chmod(mode)
 files={name:{'bytes':len(b),'sha256':hashlib.sha256(b).hexdigest(),'mode':mode} for name,mode in P.FILES.items() for b in [P.regular(out/'prefix'/name)]}
 receipt={**P.POLICY,'source_files':sources,'source_sha256':P.digest(sources),'sdk_lock_sha256':hashlib.sha256(P.regular(REPO/'build/locks/gc520-sdk.json')).hexdigest(),'files':files,'build':{'compiler':'aarch64-linux-gnu-gcc','compiler_version':run(['aarch64-linux-gnu-gcc','-dumpfullversion'],env).strip(),'strict_link':True,'target_execution':False}}
 P.validate_receipt(receipt)
 (out/'gc520-build.json').write_text(json.dumps(receipt,sort_keys=True,indent=2)+'\n');(out/'build.log').write_text('\n'.join(logs))
 # Deterministic source-only test bundle; never installed in the runtime root.
 paths=[]
 for directory in ('test-package','tests','include','src','qualified','protocols','licenses'):
  paths.extend(p for p in (SRC/directory).rglob('*') if p.is_file() and not p.is_symlink() and not any(x.startswith('build') or x=='__pycache__' for x in p.relative_to(SRC/directory).parts))
 paths.extend(SRC/name for name in ('Makefile','exports.map','README.md','LICENSE','NOTICE'))
 with tarfile.open(out/'gc520-tests-0.1.0.tar.xz','w:xz',format=tarfile.PAX_FORMAT) as tar:
  for p in sorted(paths):
   if p.suffix in ('.pyc','.o') or p.read_bytes()[:4]==b'\x7fELF':raise ValueError('test package must be source-only')
   info=tar.gettarinfo(p,arcname='gc520-tests-0.1.0/'+str(p.relative_to(SRC)));info.uid=info.gid=0;info.uname=info.gname='';info.mode=0o644;info.mtime=lock['source_date_epoch']
   with p.open('rb') as f:tar.addfile(info,f)
 return receipt
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--sdk',type=Path,required=True);p.add_argument('--directory',type=Path);p.add_argument('--verify-sdk',action='store_true');a=p.parse_args()
 try:
  if a.verify_sdk:sdk_check(a.sdk.resolve(strict=True))
  elif a.directory is None:p.error('--directory required unless --verify-sdk')
  else:build(a.sdk,a.directory)
 except (OSError,ValueError,KeyError,subprocess.SubprocessError) as e:raise SystemExit('GC520 BUILD REFUSED: '+str(e))
