#!/usr/bin/env python3
"""Build pinned public JOSE libraries in a private cache; no credentials or host install."""
from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tarfile
import urllib.request

PACKAGE = Path(__file__).resolve().parent


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    if not 1 <= args.jobs <= 16:
        parser.error("--jobs must be between 1 and 16")
    cache = args.cache.resolve()
    if any(ch.isspace() for ch in str(cache)):
        parser.error("Use a private cache path without whitespace")
    cache.mkdir(parents=True, exist_ok=True)
    lock_path = PACKAGE / "dependencies.lock.json"
    lock = json.loads(lock_path.read_text())
    identity = {
        "lock_sha256": hashlib.sha256(lock_path.read_bytes()).hexdigest(),
        "script_sha256": hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
    }
    stamp = cache / "complete.json"
    prefix = cache / "prefix"
    jansson_prefix = cache / "jansson-static"
    if stamp.is_file() and json.loads(stamp.read_text()) == identity:
        print(json.dumps({"status": "CACHED", "prefix": str(prefix)}))
        return
    env = os.environ.copy()
    env["PKG_CONFIG_PATH"] = os.pathsep.join(
        [str(jansson_prefix / "lib/pkgconfig"), str(jansson_prefix / "lib64/pkgconfig"),
         env.get("PKG_CONFIG_PATH", "")]
    )
    # Remove only earlier versions of this bootstrap's own generated shared
    # Jansson artifacts. Their system-compatible SONAME must never shadow the
    # system linker's versioned Jansson dependency through LD_LIBRARY_PATH.
    for library_dir in (prefix / "lib", prefix / "lib64"):
        for artifact in library_dir.glob("libjansson.so*"):
            artifact.unlink()
    with (cache / "build.log").open("w") as log:
        for dep in lock["additional_native_dependencies"]:
            archive = cache / dep["archive"]
            if not archive.is_file():
                if args.offline:
                    raise RuntimeError(f"Offline cache lacks {dep['name']} source archive")
                with urllib.request.urlopen(dep["url"], timeout=30) as response:
                    data = response.read(16 * 1024 * 1024 + 1)
                if len(data) > 16 * 1024 * 1024 or hashlib.sha256(data).hexdigest() != dep["sha256"]:
                    raise RuntimeError(f"{dep['name']} source digest/size mismatch")
                archive.write_bytes(data)
            if hashlib.sha256(archive.read_bytes()).hexdigest() != dep["sha256"]:
                raise RuntimeError(f"{dep['name']} cached archive digest mismatch")
            sources = cache / "sources"
            sources.mkdir(exist_ok=True)
            with tarfile.open(archive) as saved:
                saved.extractall(sources, filter="data")
            build = cache / ("build-" + dep["name"] + ("-static-jansson" if dep["name"] == "libjwt" else ""))
            install_prefix = jansson_prefix if dep["name"] == "jansson" else prefix
            command = [
                "cmake", "-S", str(sources / dep["source_dir"]), "-B", str(build),
                "-G", "Ninja", f"-DCMAKE_INSTALL_PREFIX={install_prefix}",
                "-DCMAKE_INSTALL_LIBDIR=lib", "-DCMAKE_BUILD_TYPE=Release",
                "-DCMAKE_POSITION_INDEPENDENT_CODE=ON",
            ]
            if dep["name"] == "jansson":
                command += ["-DJANSSON_BUILD_SHARED_LIBS=OFF", "-DJANSSON_WITHOUT_TESTS=ON",
                            "-DJANSSON_EXAMPLES=OFF", "-DJANSSON_BUILD_DOCS=OFF"]
            else:
                command += ["-DWITH_OPENSSL=ON", "-DWITH_GNUTLS=OFF", "-DWITH_MBEDTLS=OFF",
                            "-DWITH_JSON_C=OFF", "-DWITH_LIBCURL=OFF", "-DWITH_TESTS=OFF",
                            "-DWITH_ML_DSA=OFF", "-DEXCLUDE_DEPRECATED=ON",
                            f"-DCMAKE_PREFIX_PATH={jansson_prefix}",
                            "-DCMAKE_SHARED_LINKER_FLAGS=-Wl,--exclude-libs,ALL"]
            commands = [command, ["cmake", "--build", str(build), "--parallel", str(args.jobs)],
                        ["cmake", "--install", str(build)]]
            for command in commands:
                result = subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=300)
                if result.returncode:
                    raise RuntimeError(f"{dep['name']} build failed; inspect {cache / 'build.log'}")
    stamp.write_text(json.dumps(identity, indent=2) + "\n")
    print(json.dumps({"status": "PASS", "prefix": str(prefix),
                      "versions": {d["name"]: d["version"] for d in lock["additional_native_dependencies"]}}))


if __name__ == "__main__":
    main()
