#!/usr/bin/env python3
"""Build pinned native parser dependencies in a private prefix, never on the host."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tarfile
import urllib.request


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        while part := f.read(1024 * 1024):
            h.update(part)
    return h.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cache', required=True, type=Path)
    parser.add_argument('--jobs', type=int, default=1, choices=[1, 2])
    parser.add_argument('--musl', action='store_true')
    parser.add_argument('--offline', action='store_true')
    args = parser.parse_args()
    if platform.system() != 'Linux' or platform.machine() not in ['x86_64', 'amd64']:
        raise SystemExit('This pinned binary profile supports Linux x64 only')
    cache = args.cache.resolve()
    cache.mkdir(parents=True, exist_ok=True)
    lock_path = Path(__file__).with_name('dependencies.lock.json')
    lock = json.loads(lock_path.read_text())
    entries = {d['name']: d for d in lock['dependencies']}
    names = ['pdfium-linux-musl-x64' if args.musl else 'pdfium-linux-x64',
             'pdfium-attestation', 'IfcOpenShell', 'Boost']
    obtained = {}
    for name in names:
        entry = entries[name]
        path = cache / entry['archive']
        if not path.exists():
            if args.offline:
                raise SystemExit('Pinned dependency missing from offline cache: ' + entry['archive'])
            temporary = path.with_suffix(path.suffix + '.part')
            with urllib.request.urlopen(entry['url'], timeout=120) as source, temporary.open('xb') as output:
                total = 0
                while chunk := source.read(1024 * 1024):
                    total += len(chunk)
                    if total > entry['maximum_archive_bytes']:
                        raise SystemExit('Dependency archive exceeds the pinned finite bound')
                    output.write(chunk)
            if digest(temporary) != entry['sha256']:
                raise SystemExit('Pinned dependency digest mismatch: ' + entry['archive'])
            temporary.replace(path)
        if not path.is_file() or path.stat().st_size > entry['maximum_archive_bytes'] or digest(path) != entry['sha256']:
            raise SystemExit('Pinned dependency digest mismatch: ' + entry['archive'])
        obtained[name] = path

    def extract(path, target, strip_root):
        if target.exists():
            return
        staging = cache / (target.name + '.extracting')
        if staging.exists():
            raise SystemExit('Incomplete extraction requires inspection: ' + str(staging))
        staging.mkdir()
        with tarfile.open(path) as bundle:
            bundle.extractall(staging, filter='data')
        if strip_root:
            roots = list(staging.iterdir())
            if len(roots) != 1 or not roots[0].is_dir():
                raise SystemExit('Unexpected pinned source archive layout')
            roots[0].replace(target)
            staging.rmdir()
        else:
            staging.replace(target)

    pdfium = cache / ('pdfium-musl' if args.musl else 'pdfium')
    source, boost = cache / 'ifc-source', cache / 'boost_1_89_0'
    extract(obtained[names[0]], pdfium, False)
    extract(obtained['IfcOpenShell'], source, True)
    extract(obtained['Boost'], boost, True)
    prefix, build = cache / 'prefix', cache / 'ifc-build'
    commands = []

    def run(command):
        commands.append(list(map(str, command)))
        with (cache / 'native-build.log').open('ab') as log:
            subprocess.run(list(map(str, command)), check=True, stdout=log, stderr=subprocess.STDOUT,
                           env={**os.environ, 'CMAKE_BUILD_PARALLEL_LEVEL': str(args.jobs)})

    run(['cmake', '-S', source / 'cmake', '-B', build, '-G', 'Ninja',
         '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_CXX_FLAGS_RELEASE=-O1 -DNDEBUG',
         '-DCMAKE_INSTALL_PREFIX=' + str(prefix), '-DCMAKE_INSTALL_LIBDIR=lib',
         '-DBOOST_ROOT=' + str(boost), '-DBUILD_SHARED_LIBS=ON', '-DSCHEMA_VERSIONS=2x3;4',
         '-DBUILD_IFCGEOM=OFF', '-DBUILD_IFCPYTHON=OFF', '-DBUILD_CONVERT=OFF',
         '-DBUILD_GEOMSERVER=OFF', '-DBUILD_EXAMPLES=OFF', '-DCOLLADA_SUPPORT=OFF',
         '-DWITH_OPENCASCADE=OFF', '-DWITH_CGAL=OFF', '-DGLTF_SUPPORT=OFF',
         '-DWITH_PROJ=OFF', '-DWITH_ROCKSDB=OFF', '-DUSE_MMAP=OFF'])
    run(['cmake', '--build', build, '--parallel', args.jobs])
    run(['cmake', '--install', build])
    include = prefix / 'include/pdfium'
    include.mkdir(parents=True, exist_ok=True)
    for header in (pdfium / 'include').glob('*.h'):
        shutil.copy2(header, include / header.name)
    shutil.copy2(pdfium / 'lib/libpdfium.so', prefix / 'lib/libpdfium.so')
    licenses = prefix / 'licenses'
    licenses.mkdir(exist_ok=True)
    shutil.copytree(pdfium / 'licenses', licenses / 'pdfium', dirs_exist_ok=True)
    shutil.copy2(pdfium / 'LICENSE', licenses / 'pdfium-distributor-MIT.txt')
    shutil.copy2(source / 'COPYING', licenses / 'IfcOpenShell-GPL-3.txt')
    shutil.copy2(source / 'COPYING.LESSER', licenses / 'IfcOpenShell-LGPL-3.txt')
    shutil.copy2(boost / 'LICENSE_1_0.txt', licenses / 'Boost-BSL-1.0.txt')
    shutil.copy2(obtained['pdfium-attestation'], prefix / 'pdfium-attestation.json')
    shutil.copy2(lock_path, prefix / 'dependencies.lock.json')
    tree = {}
    for directory in ['cmake', 'src/ifcparse', 'src/plugin']:
        for path in (source / directory).rglob('*'):
            if path.is_file() and path.suffix in ['.h', '.hpp', '.cpp', '.cmake', '.txt', '.in', '.i']:
                tree[str(path.relative_to(source))] = digest(path)
    manifest = {'status': 'BUILT', 'prefix': str(prefix), 'libc': 'musl' if args.musl else 'glibc',
                'dependency_archive_sha256': {name: digest(path) for name, path in obtained.items()},
                'dependency_source_sha256': tree, 'commands': commands,
                'library_sha256': {str(path.relative_to(prefix)): digest(path)
                                   for path in (prefix / 'lib').glob('*.so*') if path.is_file()},
                'license_sha256': {str(path.relative_to(prefix)): digest(path)
                                   for path in licenses.rglob('*') if path.is_file()},
                'semantic_or_capacity_acceptance': False}
    (prefix / 'build-manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(json.dumps({'status': 'BUILT', 'prefix': str(prefix), 'libc': manifest['libc']}))


if __name__ == '__main__':
    main()
