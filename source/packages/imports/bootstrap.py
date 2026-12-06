#!/usr/bin/env python3
"""Build pinned public libcsv source into a private prefix; no host installation."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import urllib.request

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--cache", type=Path, required=True)
parser.add_argument("--offline", action="store_true")
args = parser.parse_args()
cache = args.cache.resolve()
cache.mkdir(parents=True, exist_ok=True)
dependency = json.loads(Path(__file__).with_name("dependencies.lock.json").read_text())["dependencies"][0]
archive = cache / dependency["archive"]
if not archive.exists():
    if args.offline:
        raise SystemExit("Pinned archive missing in offline cache")
    with urllib.request.urlopen(dependency["url"], timeout=30) as response:
        archive.write_bytes(response.read(2 * 1024 * 1024 + 1))
if hashlib.sha256(archive.read_bytes()).hexdigest() != dependency["sha256"]:
    raise SystemExit("Pinned libcsv source digest mismatch")
source = cache / ("libcsv-" + dependency["commit"])
if not source.exists():
    with tarfile.open(archive) as bundle:
        bundle.extractall(cache, filter="data")
prefix = cache / "prefix"
(prefix / "include").mkdir(parents=True, exist_ok=True)
(prefix / "lib").mkdir(exist_ok=True)
compiler = os.environ.get("CC", "cc")
library = prefix / "lib/libcsv.so.3.0.3"
subprocess.run([compiler, "-std=c17", "-O2", "-fPIC", "-shared", "-Wl,-soname,libcsv.so.3",
                "-I", str(source), str(source / "libcsv.c"), "-o", str(library)], check=True)
for name in ["libcsv.so.3", "libcsv.so"]:
    link = library.with_name(name)
    if link.is_symlink():
        link.unlink()
    elif link.exists():
        raise SystemExit("Refusing to replace non-symlink library alias")
    link.symlink_to(library.name)
shutil.copyfile(source / "csv.h", prefix / "include/csv.h")
shutil.copyfile(source / "COPYING", prefix / "COPYING.libcsv")
test = cache / "libcsv-upstream-tests"
subprocess.run([compiler, "-std=c17", "-O2", "-I", str(source), str(source / "test_csv.c"),
                str(source / "libcsv.c"), "-o", str(test)], check=True)
subprocess.run([str(test)], check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
print(json.dumps({"status": "PASS", "prefix": str(prefix), "upstream_tests": "PASS",
                  "sha256": dependency["sha256"]}))
