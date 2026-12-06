from __future__ import annotations
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import signal
import socket
import subprocess
import time

ROOT = Path('/home/obohanec/Documents/ChatGPT/aiheckarton startup')
BASE = Path(__file__).parent
PRIOR = BASE.parent / 'average-web-final-02'
COPY = PRIOR / 'source'
APP = COPY / 'apps/carbon-web'
REPORT = ROOT / 'apps/carbon-web/validation/average-web-final-03.json'
assert not REPORT.exists()
started = time.monotonic()

def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()

prior = json.loads((ROOT / 'apps/carbon-web/validation/average-web-final-02.json').read_text())
assert prior['source_stable']
before = prior['source_before']
assert before == {p: sha(COPY / p) for p in before} == {p: sha(ROOT / p) for p in before}
dependencies = prior['dependencies_before']
assert dependencies == {p: sha(p) for p in dependencies}
unit = json.loads((PRIOR / 'unit-vitest.json').read_text())
assert unit['numFailedTests'] == unit['numFailedTestSuites'] == 0
runs = [row for row in prior['runs'] if row['name'] in ('typecheck', 'unit')]
assert len(runs) == 2 and all(row['exit_code'] == 0 for row in runs)
for row in runs:
    row['reused_exact_immutable_source_receipt'] = True
env = dict(os.environ, CI='1', TMPDIR=str(Path.home() / '.cache/bc-browser-temp'))
for key in ('BC_PHYSICAL_NATIVE_FIXTURE', 'BC_PV_NATIVE_DRIVER', 'BC_PV_NATIVE_PROOF'):
    env.pop(key, None)
error = browser = None

def run(name, command, timeout):
    start = time.monotonic()
    child = subprocess.Popen(command, cwd=APP, env=env, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, text=True, start_new_session=True)
    try:
        out, err = child.communicate(timeout=timeout)
    except BaseException:
        os.killpg(child.pid, signal.SIGTERM)
        try:
            child.communicate(timeout=10)
        except subprocess.TimeoutExpired:
            os.killpg(child.pid, signal.SIGKILL)
            child.communicate()
        raise
    (BASE / (name + '.stdout')).write_text(out)
    (BASE / (name + '.stderr')).write_text(err)
    result = {'name': name, 'command': command, 'cwd': str(APP), 'exit_code': child.returncode,
              'seconds': time.monotonic() - start,
              'stdout': str(BASE / (name + '.stdout')), 'stderr': str(BASE / (name + '.stderr'))}
    runs.append(result)
    (BASE / 'progress.json').write_text(json.dumps(runs, indent=2) + '\n')
    if child.returncode:
        raise RuntimeError(name + ': ' + out[-1500:] + err[-1500:])

try:
    with socket.socket() as probe:
        probe.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        probe.bind(('127.0.0.1', 5173))
    run('browser', ['node', 'node_modules/@playwright/test/cli.js', 'test', '--config',
                   'playwright.config.ts', '--reporter=json', '--output',
                   str(BASE / 'browser-artifacts')], 900)
    browser = json.loads((BASE / 'browser.stdout').read_text())
    assert browser['stats']['expected'] >= 95
    assert not browser['stats']['unexpected'] and not browser['stats']['skipped']
    assert not browser['stats']['flaky']
    run('build', ['node', 'node_modules/vite/bin/vite.js', 'build', '--outDir',
                 str(BASE / 'dist')], 180)
except Exception as caught:
    error = repr(caught)
finally:
    if browser is None and (BASE / 'browser.stdout').exists():
        browser = json.loads((BASE / 'browser.stdout').read_text())
    copied_after = {p: sha(COPY / p) for p in before}
    live_after = {p: sha(ROOT / p) for p in before}
    dependencies_after = {p: sha(p) for p in dependencies}
    stable = before == copied_after == live_after and dependencies == dependencies_after
    artifacts = {str(p.relative_to(BASE)): {'sha256': sha(p), 'bytes': p.stat().st_size}
                 for p in sorted((BASE / 'dist').rglob('*')) if p.is_file()}
    report = {'status': 'PASS' if error is None and stable else 'FAIL',
              'scope': 'Frozen current web: source-identical full unit/typecheck receipts from02, '
                       'unchanged95 Chromium including AVG and production Vite build. Short '
                       'known-working HOME TMPDIR only; no test/flags/time/budget/product edits. '
                       'Actual C/API/worker500 remains separately connected03.',
              'created_at': datetime.now(timezone.utc).isoformat(),
              'seconds': time.monotonic() - started, 'error': error,
              'source_copy': str(COPY), 'source_before': before,
              'copied_source_after': copied_after, 'live_source_after': live_after,
              'source_stable': stable, 'dependencies_before': dependencies,
              'dependencies_after': dependencies_after, 'runs': runs,
              'unit_source_receipt': 'apps/carbon-web/validation/average-web-final-02.json',
              'unit_source_receipt_sha256': sha(ROOT / 'apps/carbon-web/validation/average-web-final-02.json'),
              'unit_stats': {k: unit[k] for k in ('numTotalTests', 'numPassedTests',
                             'numFailedTests', 'numPendingTests', 'numTotalTestSuites')},
              'browser_stats': browser['stats'] if browser else None,
              'build_file_count': len(artifacts),
              'build_bytes': sum(v['bytes'] for v in artifacts.values()),
              'build_artifacts': artifacts,
              'boundaries': ['Two preexisting optional native-fixture unit cases pending without '
                             'their env; no new case hidden or weakened',
                             'Synthetic contract API browser fixtures are not real JWT/TLS '
                             'or public native authorization proof',
                             'No deployment or normative/fullB4/10k average acceptance claimed']}
    REPORT.write_text(json.dumps(report, indent=2) + '\n')
    (BASE / 'exit.json').write_text(json.dumps({'status': report['status'], 'error': error,
                                              'seconds': report['seconds']}) + '\n')
    print(json.dumps({'status': report['status'], 'error': error,
                      'unit': report['unit_stats'], 'browser': report['browser_stats'],
                      'build_file_count': len(artifacts)}), flush=True)
