#!/usr/bin/env python3
"""Verify/install pinned Mesa as DATA in a staged root. Never execute the payload."""
import argparse
import hashlib
import io
import json
import lzma
import os
from pathlib import Path, PurePosixPath
import shutil
import re
import stat
import struct
import tarfile
import tempfile
from urllib.parse import urlsplit
import urllib.request

REPO = Path(__file__).resolve().parents[1]
DEFAULT_ARCHIVE = REPO/'mesa-candidate/prebuilt/mesa-26.3.1-nv12-r1.arm64.tar.xz'
LIMIT = 64 * 1024**2
EXPANDED = 128 * 1024**2
ID = 'mesa-26.3.1-nv12-r1'
PREFIX = '/opt/lumenos/mesa/26.3.1-nv12-r1'
LIBRARIES = ('lib/libEGL_mesa.so.0.0.0', 'lib/libgbm.so.1.0.0',
             'lib/libgallium-26.3.1.so', 'lib/gbm/dri_gbm.so')
PRODUCER = {
    'version':'26.3.1',
    'source_sha256':'4e4e438eac7b840a9383988cbb7c08dad8041da544b9319fc26d319fa7348961',
    'extra_commit':'91675a984a60c361cf3a7dd63811b64d04287bea',
    'patch_sha256':'a17c9cc778cf6323a5e213d2e34f043676542902ac8bbb73dd23565a3b2c96cc',
}
QUALIFICATION={'default_profile':'stock','original_prefix':'scoped-display-runtime-pass',
               'relocated_prefix':'unqualified'}
# Canonical JSON SHA256 of the eight reviewed source-license records, verified
# independently against Mesa26.3.1 source. Neither candidate metadata nor a
# freely edited lock may silently reduce the license set or promote its scope.
LICENSE_MANIFEST_SHA256='0e8ad33a9499df12cbf49b136a913b466affafc15e76043f2648e1d3aeb6dd84'


def sha(data):
    return hashlib.sha256(data).hexdigest()


def license_manifest_sha256(files):
    return sha(json.dumps(files,sort_keys=True,separators=(',',':'),allow_nan=False).encode())


def check_lock(lock):
    if not isinstance(lock,dict):raise ValueError('Mesa lock must be an object')
    if lock.get('schema') != 1 or lock.get('id') != ID or lock.get('install_prefix') != PREFIX:
        raise ValueError('unsupported Mesa identity/prefix')
    if lock.get('archive_sha256') != '71de3e04dac44500128e1d004bad4f394394c05b18548c71cd9fe9ca5d0ae8ee' or lock.get('archive_bytes') != 3853576:
        raise ValueError('Mesa archive differs from reviewed identity')
    if lock.get('archive_prefix') != 'home/mirror/mesa-candidates/' + ID:
        raise ValueError('unsupported archive prefix')
    if any(lock.get(key)!=value for key,value in PRODUCER.items()):
        raise ValueError('Mesa producer metadata differs from reviewed source/patch')
    if lock.get('qualification')!=QUALIFICATION:
        raise ValueError('Mesa qualification scope differs from reviewed evidence')
    if license_manifest_sha256(lock.get('license_files'))!=LICENSE_MANIFEST_SHA256:
        raise ValueError('Mesa license manifest differs from reviewed source files')


def validate_receipt(receipt,lock):
    """Validate build/release metadata against the independently approved lock."""
    check_lock(lock)
    expected={'schema':1,'id':ID,'state':'installed','prefix':PREFIX,
              'archive_sha256':lock['archive_sha256'],'archive_bytes':lock['archive_bytes'],
              **PRODUCER,'license_manifest_sha256':LICENSE_MANIFEST_SHA256,
              'qualification':QUALIFICATION,'default_profile':'stock'}
    if not isinstance(receipt,dict) or any(receipt.get(k)!=v for k,v in expected.items()):
        raise ValueError('Mesa receipt producer/qualification differs from approved identity')
    files=receipt.get('files');links=receipt.get('symlinks')
    if not isinstance(files,dict) or not isinstance(links,dict) or not set(LIBRARIES)<=set(files):
        raise ValueError('Mesa receipt missing four libraries/file inventory')
    for name,record in files.items():
        canonical(name)
        if not isinstance(record,dict) or type(record.get('bytes'))is not int or not 0<record['bytes']<=LIMIT or not re.fullmatch(r'[0-9a-f]{64}',str(record.get('sha256',''))):
            raise ValueError('Mesa receipt invalid file record')
    for name,record in lock['license_files'].items():
        if files.get('share/licenses/mesa/'+name)!=record:
            raise ValueError('Mesa receipt incomplete/different license inventory')
    for name,target in links.items():
        canonical(name)
        if len(canonical(target).parts)!=1:raise ValueError('Mesa receipt symlink escapes directory')
    return receipt


def source_bytes(lock, archive=None):
    check_lock(lock)
    if archive is not None:
        # O_NONBLOCK prevents a FIFO from blocking open; fstat rejects every
        # non-regular object BEFORE reading. Retain this exact fd throughout.
        fd=os.open(archive,os.O_RDONLY|os.O_CLOEXEC|os.O_NOFOLLOW|os.O_NONBLOCK)
        try:
            before=os.fstat(fd)
            if not stat.S_ISREG(before.st_mode):raise ValueError('Mesa archive must be a regular file')
            if before.st_size!=lock['archive_bytes']:raise ValueError('Mesa archive size/SHA256 mismatch')
            body=bytearray()
            while len(body)<=lock['archive_bytes']:
                chunk=os.read(fd,min(1024**2,lock['archive_bytes']+1-len(body)))
                if not chunk:break
                body.extend(chunk)
            after=os.fstat(fd)
            fields=('st_dev','st_ino','st_size','st_mtime_ns','st_ctime_ns')
            if any(getattr(before,key)!=getattr(after,key)for key in fields):
                raise ValueError('Mesa archive changed during retained-fd read')
            body=bytes(body)
        finally:os.close(fd)
    else:
        url = urlsplit(lock.get('url') or '')
        if url.scheme != 'https' or not url.hostname or url.username or url.password or url.query or url.fragment:
            raise ValueError('Mesa immutable URL not published; provide --archive / LUMENOS_MESA_ARCHIVE')
        with urllib.request.urlopen(url.geturl(), timeout=60) as stream:
            if urlsplit(stream.geturl()).scheme != 'https':
                raise ValueError('Mesa redirect downgraded HTTPS')
            body = stream.read(lock['archive_bytes'] + 1)
    if len(body) != lock['archive_bytes'] or sha(body) != lock['archive_sha256']:
        raise ValueError('Mesa archive size/SHA256 mismatch')
    return body


def canonical(name):
    if not isinstance(name,str):raise ValueError('Mesa path must be text')
    path = PurePosixPath(name)
    if not name or '\\' in name or '\0' in name or path.is_absolute() or '..' in path.parts or str(path) != name:
        raise ValueError('noncanonical Mesa archive path')
    return path


def unpack(body, prefix):
    # Never use extractall, execute scripts, or allow a symlink to become a parent.
    with lzma.LZMAFile(io.BytesIO(body)) as stream:
        expanded = stream.read(EXPANDED + 1)
    if len(expanded) > EXPANDED:
        raise ValueError('Mesa expansion exceeds limit')
    files, links, names = {}, {}, set()
    base = PurePosixPath(prefix)
    with tarfile.open(fileobj=io.BytesIO(expanded),mode='r:') as archive:
        for index, member in enumerate(archive):
            if index > 512: raise ValueError('too many Mesa members')
            path = canonical(member.name.rstrip('/') if member.isdir() else member.name)
            if not path.is_relative_to(base): raise ValueError('Mesa member outside prefix')
            name = str(path.relative_to(base))
            if name in names: raise ValueError('duplicate Mesa member')
            names.add(name)
            if member.mode & 0o7000: raise ValueError('special Mesa mode')
            if member.isdir(): continue
            if member.issym():
                target = canonical(member.linkname)
                if len(target.parts) != 1: raise ValueError('Mesa link must be a same-directory basename')
                links[name] = str(target)
            elif member.isfile() and 0 < member.size <= LIMIT:
                files[name] = archive.extractfile(member).read(member.size+1)
                if len(files[name]) != member.size: raise ValueError('short Mesa member')
            else: raise ValueError('unsupported Mesa member')
    for name,target in links.items():
        destination = str(PurePosixPath(name).parent / target)
        seen = {name}
        while destination in links:
            if destination in seen: raise ValueError('cyclic Mesa symlink')
            seen.add(destination)
            destination = str(PurePosixPath(destination).parent / links[destination])
        if destination not in files: raise ValueError('dangling Mesa symlink')
    for name in files.keys() | links.keys():
        if any(str(parent) in links for parent in PurePosixPath(name).parents):
            raise ValueError('Mesa symlink parent')
    for name in LIBRARIES:
        data = files.get(name,b'')
        if len(data)<64 or data[:6]!=b'\x7fELF\x02\x01' or struct.unpack_from('<HH',data,16)!=(3,183):
            raise ValueError('Mesa library is not AArch64 ELF DSO: '+name)
    vendor = json.loads(files['share/glvnd/egl_vendor.d/50_mesa.json'])
    if vendor.get('ICD',{}).get('library_path')!='libEGL_mesa.so.0':
        raise ValueError('Mesa GLVND record must use reviewed SONAME')
    if 'share/drirc.d/00-mesa-defaults.conf' not in files:
        raise ValueError('Mesa drirc data missing')
    return files, links


def install(root, lock, body, license_root=REPO/'licenses/mesa-26.3.1'):
    check_lock(lock)
    if len(body)!=lock['archive_bytes'] or sha(body)!=lock['archive_sha256']:
        raise ValueError('Mesa invocation archive mismatch')
    root = Path(root).resolve(strict=True)
    if root == Path('/'): raise ValueError('staged image root required')
    files,links = unpack(body,lock['archive_prefix'])
    for name,record in lock['license_files'].items():
        canonical(name)
        data=(license_root/name).read_bytes()
        if len(data)!=record['bytes'] or sha(data)!=record['sha256']:
            raise ValueError('Mesa license input differs from lock')
        files['share/licenses/mesa/'+name]=data
    dest=root/PREFIX.lstrip('/')
    # Caller supplies a fresh staged tree; never replace an installed prefix.
    for path in (root/'opt',root/'opt/lumenos',dest.parent):
        if path.is_symlink(): raise ValueError('Mesa destination has symlink parent')
        path.mkdir(exist_ok=True,mode=0o755)
    if os.path.lexists(dest): raise ValueError('Mesa destination already exists')
    staging=Path(tempfile.mkdtemp(prefix='.mesa-',dir=dest.parent))
    staging.chmod(0o755)
    try:
        for name,data in sorted(files.items()):
            target=staging/name; target.parent.mkdir(parents=True,exist_ok=True,mode=0o755)
            target.write_bytes(data);target.chmod(0o644)
        for name,target in sorted(links.items()):
            (staging/name).symlink_to(target)
        # mkdir(parents=True) uses default permissions for intermediate parents;
        # normalize the fresh tree independently of the developer's umask.
        for path in staging.rglob('*'):
            if path.is_dir() and not path.is_symlink():path.chmod(0o755)
        receipt={'schema':1,'id':ID,'state':'installed','prefix':PREFIX,
                 'archive_sha256':lock['archive_sha256'],'archive_bytes':lock['archive_bytes'],
                 **{key:lock[key]for key in PRODUCER},
                 'license_manifest_sha256':license_manifest_sha256(lock['license_files']),
                 'qualification':lock['qualification'],'default_profile':'stock',
                 'files':{n:{'bytes':len(d),'sha256':sha(d)}for n,d in sorted(files.items())},
                 'symlinks':links}
        (staging/'component.json').write_text(json.dumps(receipt,sort_keys=True,indent=2)+'\n')
        (staging/'component.json').chmod(0o644)
        staging.rename(dest)
    finally:
        if staging.exists(): shutil.rmtree(staging)
    return receipt


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--lock',type=Path,default=REPO/'build/locks/mesa.json')
    p.add_argument('--archive',type=Path,default=os.environ.get('LUMENOS_MESA_ARCHIVE') or DEFAULT_ARCHIVE)
    p.add_argument('--root',type=Path)
    p.add_argument('--receipt',type=Path)
    p.add_argument('--verify-only',action='store_true')
    args=p.parse_args();lock=json.loads(args.lock.read_text())
    body=source_bytes(lock,args.archive)
    if args.verify_only:
        unpack(body,lock['archive_prefix']);print('PASS pinned Mesa data artifact');return
    if args.root is None or args.receipt is None: p.error('--root and --receipt required')
    receipt=install(args.root,lock,body)
    args.receipt.write_text(json.dumps(receipt,sort_keys=True,indent=2)+'\n')
    print('Mesa installed under /opt; stock profile retained; relocation runtime unqualified')


if __name__=='__main__':
    try: main()
    except (OSError,ValueError,KeyError,tarfile.TarError) as error:
        raise SystemExit('REFUSED: '+str(error))
