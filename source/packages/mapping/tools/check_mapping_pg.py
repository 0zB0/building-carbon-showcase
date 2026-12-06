#!/usr/bin/env python3
"""Isolated peer-only PG18 proof of actual mapping handlers and durable C worker.

Trusted synthetic source publication and direct test-only actor injection are
explicit fixture boundaries, with no signing keys, tokens or production bypass.
"""
from __future__ import annotations
import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import pwd
import re
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[3]

def manifest():
    paths = [ROOT / "CMakeLists.txt"]
    for directory in ["apps/carbon-api", "packages/domain", "packages/calculation", "packages/contracts", "packages/scenarios",
                      "packages/persistence", "packages/identity", "packages/jobs", "packages/imports", "packages/base-import-jobs", "packages/calculation-jobs", "packages/comparisons", "packages/mapping"]:
        paths.extend(p for p in (ROOT / directory).rglob("*") if p.is_file() and p.suffix in [".c", ".h", ".inc", ".sql", ".py", ".json"] and "validation" not in p.parts)
    return {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(set(paths))}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--native-prefix", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--fixture", type=Path, default=ROOT / "packages/mapping/tests/context.json")
    args = parser.parse_args()
    assert os.getuid() != 0
    user = pwd.getpwuid(os.getuid()).pw_name
    assert re.fullmatch(r"[A-Za-z0-9_.-]+", user)
    env = {k: v for k, v in os.environ.items() if not k.startswith("PG")}
    env["ASAN_OPTIONS"] = "detect_leaks=1:halt_on_error=1"
    env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
    directory = Path(tempfile.mkdtemp(prefix="carbon-mapping-pg-")); directory.chmod(0o700)
    socket = directory / "socket"; socket.mkdir(mode=0o700)
    artifacts = directory / "artifacts"; artifacts.mkdir(mode=0o700)
    commands, checks = [], []
    started = False; status = "FAIL"; error = None; before = manifest()
    prefix = args.native_prefix.resolve(); binary = args.binary.resolve()
    binary_before = hashlib.sha256(binary.read_bytes()).hexdigest()
    build_archives = {str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(binary.parent.glob("libcarbon*.a"))}
    fixture_before = hashlib.sha256(args.fixture.read_bytes()).hexdigest()
    def run(argv, timeout=180):
        time_start = time.monotonic()
        result = subprocess.run([str(v) for v in argv], cwd=ROOT, env=env, text=True, capture_output=True, timeout=timeout)
        commands.append({"command": [str(v) for v in argv], "exit_code": result.returncode,
                         "seconds": round(time.monotonic() - time_start, 3), "stdout": result.stdout, "stderr": result.stderr})
        if result.returncode:
            raise RuntimeError(result.stdout[-4000:] + result.stderr[-6000:])
        return result
    try:
        run([prefix / "bin/initdb", "-D", directory / "data", "--no-instructions", "--encoding=UTF8", "--locale=C",
             "--auth-local=peer", "--auth-host=reject", f"--username={user}"])
        options = f"-k {socket} -h '' -p 55449 -c unix_socket_permissions=0700 -c fsync=on"
        run([prefix / "bin/pg_ctl", "-D", directory / "data", "-l", directory / "postgres.log", "-o", options, "-w", "start"])
        started = True
        connection = f"host={socket} port=55449 dbname=postgres user={user} connect_timeout=5"
        migrations = sorted((ROOT / "packages").glob("*/migrations/*.sql"), key=lambda path: (path.name, str(path)))
        for migration in migrations:
            run([prefix / "bin/psql", "--dbname", connection, "-X", "--set=ON_ERROR_STOP=1", "--file", migration])
        result = run([binary, connection, artifacts, args.fixture.resolve()])
        checks = [json.loads(line) for line in result.stdout.splitlines() if line.startswith("{")]
        assert len(checks) >= 6 and all(check["status"] == "PASS" for check in checks)
        empty = next(c for c in checks if c["check"] == "frozen_EXT_empty_slot_hash_projection")
        fixture = json.loads(args.fixture.read_text())
        projection = {"project": fixture["base"]["project_revision"]["project_id"], "slot": "mapping_rules", "current": None}
        assert empty["slot_etag"] == hashlib.sha256(json.dumps(projection,sort_keys=True,separators=(",",":"),ensure_ascii=False).encode()).hexdigest()
        durable_sql = "SELECT (SELECT count(*) FROM carbon.records WHERE kind='MappingPreview')::text||'|'||(SELECT count(*) FROM carbon.heads WHERE slot_kind='mapping')::text||'|'||(SELECT count(*) FROM carbon.jobs WHERE status='succeeded')::text"
        durable = run([prefix / "bin/psql", "--dbname", connection, "-XAt", "--set=ON_ERROR_STOP=1", "-c", durable_sql]).stdout.strip()
        run([prefix / "bin/pg_ctl", "-D", directory / "data", "-m", "fast", "-w", "stop"]); started = False
        run([prefix / "bin/pg_ctl", "-D", directory / "data", "-l", directory / "postgres.log", "-o", options, "-w", "start"]); started = True
        assert run([prefix / "bin/psql", "--dbname", connection, "-XAt", "--set=ON_ERROR_STOP=1", "-c", durable_sql]).stdout.strip() == durable
        checks.append({"check": "restart_preserves_mapping_previews_heads_and_completed_jobs", "status": "PASS"})
        status = "PASS"
    except Exception as exc:
        error = f"{type(exc).__name__}: {exc}"
        for command in commands:
            if command["command"][0] == str(binary):
                checks = [json.loads(line) for line in command["stdout"].splitlines() if line.startswith("{")]
    finally:
        if started:
            try:
                run([prefix / "bin/pg_ctl", "-D", directory / "data", "-m", "fast", "-w", "stop"]); started = False
            except Exception as exc:
                error = (error or "") + f"; shutdown: {exc}"; status = "FAIL"
        after = manifest()
        binary_after = hashlib.sha256(binary.read_bytes()).hexdigest()
        archives_after = {str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(binary.parent.glob("libcarbon*.a"))}
        if before != after or binary_before != binary_after or build_archives != archives_after:
            status = "FAIL"
            error = (error + "; " if error else "") + "source or binary/archive changed during execution; development diagnostic only"
        # Shared root files may be under active integration by another owner.
        # A successful run with source drift is evidence of execution only.
        proof = {"status": status, "error": error, "executed_at": datetime.now(timezone.utc).isoformat(),
                 "scope": "actual_C_mapping_handlers_worker_private_PG18_FS; trusted_test_actor_and_source_seed",
                 "checks": checks, "commands": commands, "source_files": before, "sources_unchanged": before == after,
                 "binary": str(binary), "binary_sha256": binary_before, "binary_unchanged": binary_before == binary_after,
                 "build_archives": build_archives, "build_archives_unchanged": build_archives == archives_after,
                 "fixture":str(args.fixture.resolve()),"fixture_sha256":fixture_before,
                 "sanitizers": ["address", "undefined", "leak_detection"],
                 "isolation": {"private_socket_only": True, "existing_OS_peer_identity": True, "new_credentials_created": False,
                               "existing_credentials_modified": False, "server_stopped": not started},
                 "unverified": ["real OIDC login", "production HTTP identity", "Cloudflare", "browser connected workflow", "production deployment"]}
        args.output.parent.mkdir(parents=True, exist_ok=True); args.output.write_text(json.dumps(proof, indent=2) + "\n")
        print(json.dumps({"status": status, "checks": len(checks), "error": error, "sources_unchanged": before == after, "proof": str(args.output)}))
    return 0 if status == "PASS" else 1

if __name__ == "__main__":
    raise SystemExit(main())
