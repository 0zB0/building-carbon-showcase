#!/usr/bin/env python3
"""Build pinned local-only Tesseract/Leptonica and fixed eng+slv language data."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import urllib.request


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cache', type=Path, required=True)
    p.add_argument('--jobs', type=int, choices=[1, 2], default=1)
    p.add_argument('--offline', action='store_true')
    a = p.parse_args()
    cache = a.cache.resolve()
    cache.mkdir(parents=True, exist_ok=True)
    lockpath = Path(__file__).with_name('ocr-dependencies.lock.json')
    lock = json.loads(lockpath.read_text())
    obtained = {}
    for entry in lock['dependencies']:
        path = cache / entry['archive']
        if not path.exists():
            if a.offline:
                raise SystemExit('Missing pinned OCR dependency: ' + path.name)
            temporary = path.with_suffix(path.suffix + '.part')
            with urllib.request.urlopen(entry['url'], timeout=120) as source, temporary.open('xb') as out:
                total = 0
                while chunk := source.read(1024 * 1024):
                    total += len(chunk)
                    if total > entry['maximum_archive_bytes']:
                        raise SystemExit('OCR dependency exceeds finite archive limit')
                    out.write(chunk)
            if digest(temporary) != entry['sha256']:
                raise SystemExit('OCR dependency SHA-256 mismatch: ' + path.name)
            temporary.replace(path)
        if not path.is_file() or path.stat().st_size > entry['maximum_archive_bytes'] or digest(path) != entry['sha256']:
            raise SystemExit('OCR dependency SHA-256 mismatch: ' + path.name)
        obtained[entry['name']] = path

    def extract(name, directory):
        archive, target = obtained[name], cache / directory
        with tarfile.open(archive) as bundle:
            members = bundle.getmembers()
            roots = {m.name.split('/')[0] for m in members if m.name}
            assert len(roots) == 1
            root = roots.pop()
            if not target.exists():
                staging = cache / (directory + '.extracting')
                staging.mkdir()
                bundle.extractall(staging, filter='data')
                (staging / root).replace(target)
                staging.rmdir()
            for member in members:
                if member.isfile():
                    relative = Path(member.name).relative_to(root)
                    expected = hashlib.sha256(bundle.extractfile(member).read()).hexdigest()
                    assert digest(target / relative) == expected, 'Changed extracted OCR source: ' + str(relative)
        return target

    lept = extract('Leptonica', 'leptonica-source')
    tess = extract('Tesseract', 'tesseract-source')
    prefix = cache / 'prefix'
    commands = []

    def run(command):
        commands.append(list(map(str, command)))
        with (cache / 'ocr-build.log').open('ab') as log:
            subprocess.run(list(map(str, command)), check=True, stdout=log, stderr=subprocess.STDOUT,
                           env={**os.environ, 'CMAKE_BUILD_PARALLEL_LEVEL': str(a.jobs)})

    common = ['-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DBUILD_SHARED_LIBS=ON',
              '-DCMAKE_INSTALL_PREFIX=' + str(prefix), '-DCMAKE_INSTALL_LIBDIR=lib',
              '-DCMAKE_C_FLAGS_RELEASE=-O2 -DNDEBUG', '-DCMAKE_CXX_FLAGS_RELEASE=-O2 -DNDEBUG',
              '-DCMAKE_BUILD_WITH_INSTALL_RPATH=ON', '-DCMAKE_INSTALL_RPATH=$ORIGIN']
    run(['cmake', '-S', lept, '-B', cache / 'leptonica-build'] + common +
        ['-DBUILD_PROG=OFF', '-DSW_BUILD=OFF'] +
        ['-DENABLE_' + codec + '=OFF' for codec in ['ZLIB', 'PNG', 'GIF', 'JPEG', 'TIFF', 'WEBP', 'OPENJPEG']])
    run(['cmake', '--build', cache / 'leptonica-build', '--parallel', a.jobs])
    run(['cmake', '--install', cache / 'leptonica-build'])
    run(['cmake', '-S', tess, '-B', cache / 'tesseract-build'] + common +
        ['-DCMAKE_PREFIX_PATH=' + str(prefix), '-DBUILD_TRAINING_TOOLS=OFF', '-DBUILD_TESTS=OFF',
         '-DOPENMP_BUILD=OFF', '-DGRAPHICS_DISABLED=ON', '-DDISABLED_LEGACY_ENGINE=ON',
         '-DDISABLE_ARCHIVE=ON', '-DDISABLE_CURL=ON', '-DDISABLE_TIFF=ON',
         '-DENABLE_NATIVE=OFF', '-DENABLE_LTO=OFF', '-DENABLE_PRECOMPILED_HEADERS=OFF',
         '-DENABLE_CCACHE=OFF'])
    run(['cmake', '--build', cache / 'tesseract-build', '--parallel', a.jobs])
    run(['cmake', '--install', cache / 'tesseract-build'])
    data = prefix / 'share/tessdata'
    data.mkdir(parents=True, exist_ok=True)
    for lang in ['eng', 'slv']:
        shutil.copy2(obtained['tessdata-fast-' + lang], data / (lang + '.traineddata'))
    licenses = prefix / 'licenses'
    licenses.mkdir(exist_ok=True)
    for source, name in [(tess / 'LICENSE', 'Tesseract-Apache-2.0.txt'),
                         (lept / 'leptonica-license.txt', 'Leptonica-BSD-2-Clause.txt'),
                         (obtained['tessdata-fast-license'], 'tessdata-fast-Apache-2.0.txt')]:
        shutil.copy2(source, licenses / name)
    shutil.copy2(lockpath, prefix / 'ocr-dependencies.lock.json')
    sources = {str(f.relative_to(cache)): digest(f) for directory in [tess, lept]
               for f in directory.rglob('*') if f.is_file() and f.suffix in ['.c', '.h', '.cpp', '.hpp', '.txt', '.cmake']}
    manifest = {'status': 'BUILT', 'profile': 'fixed_eng_slv_LSTM_only_no_network_no_openmp_no_image_codecs',
                'commands': commands, 'source_sha256': sources,
                'dependency_archive_sha256': {name: digest(path) for name, path in obtained.items()},
                'runtime_sha256': {str(f.relative_to(prefix)): digest(f)
                                   for directory in [prefix / 'lib', data] for f in directory.glob('*')
                                   if f.is_file() and ('.so' in f.name or f.suffix == '.traineddata')},
                'license_sha256': {str(f.relative_to(prefix)): digest(f) for f in licenses.iterdir()},
                'quality_acceptance': False}
    (prefix / 'ocr-build-manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(json.dumps({'status': 'BUILT', 'prefix': str(prefix), 'runtime_sha256': manifest['runtime_sha256']}))


if __name__ == '__main__':
    main()
