#!/usr/bin/env python3
"""Build SHA-pinned libarchive into an owned private prefix; no host install.

The ordinary ZIP writer retains stored entries. Verified-V2 reports also use
deflate6 via the already required zlib backend. Every other optional codec,
crypto, XML, archive CLI, xattr and ACL backend remains disabled.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tarfile
import urllib.request
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--cache',required=True,type=Path);p.add_argument('--offline',action='store_true');p.add_argument('--jobs',type=int,default=4)
a=p.parse_args();assert 1<=a.jobs<=16
cache=a.cache.resolve();cache.mkdir(parents=True,exist_ok=True)
lock=Path(__file__).with_name('dependencies.lock.json');dep=json.loads(lock.read_text())['dependencies'][0]
identity={'lock_sha256':hashlib.sha256(lock.read_bytes()).hexdigest(),'bootstrap_sha256':hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),'compiler':os.environ.get('CC','cc')}
stamp=cache/'complete.json'
if stamp.is_file() and json.loads(stamp.read_text())==identity:
 print(json.dumps({'status':'CACHED','prefix':str(cache/'prefix')}));raise SystemExit(0)
archive=cache/dep['archive']
if not archive.is_file():
 if a.offline:raise SystemExit('Pinned public source archive unavailable offline')
 with urllib.request.urlopen(dep['url'],timeout=30) as r:data=r.read(10*1024*1024+1)
 if len(data)>10*1024*1024:raise SystemExit('Public archive exceeds finite download limit')
 archive.write_bytes(data)
if hashlib.sha256(archive.read_bytes()).hexdigest()!=dep['sha256']:raise SystemExit('Pinned public source digest mismatch')
source=cache/('libarchive-'+dep['version'])
if not source.is_dir():
 with tarfile.open(archive) as bundle:bundle.extractall(cache,filter='data')
# Minimal local vendor derivation; the release archive itself stays upstream-pinned.
derivation=dep['source_derivation']
zip_source=source/derivation['path']
zip_bytes=zip_source.read_bytes()
zip_sha=hashlib.sha256(zip_bytes).hexdigest()
if zip_sha==derivation['upstream_file_sha256']:
 original="\tfree(zip->buf);\n\tarchive_entry_free(zip->entry);"
 replacement="""#ifdef HAVE_ZLIB_H
	/* Fatal output errors can bypass finish_entry. Normal completion already
	 * ends the compressor and clears state before this final cleanup. */
	if (zip->entry_compression == COMPRESSION_DEFLATE &&
	    zip->stream.deflate.state != NULL)
		(void)deflateEnd(&zip->stream.deflate);
#endif
	free(zip->buf);
	archive_entry_free(zip->entry);"""
 source_text=zip_bytes.decode('utf-8')
 if source_text.count(original)!=1:raise SystemExit('Pinned ZIP cleanup context mismatch')
 zip_bytes=source_text.replace(original,replacement).encode('utf-8')
 if hashlib.sha256(zip_bytes).hexdigest()!=derivation['derived_file_sha256']:
  raise SystemExit('Pinned derived ZIP source digest mismatch')
 zip_source.write_bytes(zip_bytes)
elif zip_sha!=derivation['derived_file_sha256']:
 raise SystemExit('Unexpected ZIP vendor source bytes')
flags=['OPENSSL','MBEDTLS','NETTLE','MD','LIBB2','LZ4','LZO','LZMA','ZSTD','BZip2','LIBXML2','BSDXML','EXPAT','WIN32_XMLLITE','PCREPOSIX','PCRE2POSIX','CNG','TAR','CPIO','CAT','UNZIP','XATTR','ACL','ICONV','TEST','COVERAGE']
command=['cmake','-S',source,'-B',cache/'build','-G','Ninja','-DCMAKE_BUILD_TYPE=Release','-DBUILD_SHARED_LIBS=ON','-DCMAKE_INSTALL_LIBDIR=lib','-DCMAKE_INSTALL_PREFIX='+str(cache/'prefix'),'-DENABLE_ZLIB=ON']+['-DENABLE_'+x+'=OFF' for x in flags]
with (cache/'build.log').open('w') as log:
 for cmd in (command,['cmake','--build',cache/'build','--parallel',str(a.jobs)],['cmake','--install',cache/'build']):
  subprocess.run(list(map(str,cmd)),check=True,stdout=log,stderr=subprocess.STDOUT)
  if cmd is command and '#define HAVE_ZLIB_H 1' not in (cache/'build/config.h').read_text():
   raise SystemExit('Required existing zlib backend unavailable')
stamp.write_text(json.dumps(identity,indent=2)+'\n')
print(json.dumps({'status':'PASS','prefix':str(cache/'prefix'),'source_sha256':dep['sha256'],'upstream_full_tests':'NOT_RUN','application_profile':'native stored ZIP plus verified-V2 deflate6 (existing zlib only)'}))
