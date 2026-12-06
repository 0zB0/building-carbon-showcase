from __future__ import annotations
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import time

ROOT = Path('/home/obohanec/Documents/ChatGPT/aiheckarton startup')
BASE = Path(__file__).parent
COPY = BASE / 'source'
APP = COPY / 'apps/carbon-web'
REPORT = ROOT / 'apps/carbon-web/validation/average-web-final-02.json'
assert not REPORT.exists() and not COPY.exists()
started = time.monotonic()
excluded = {'node_modules', '.git', 'dist', 'validation', 'test-results',
            'test-results-connected', 'playwright-report', '__pycache__', '.cache'}

def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()

def ignore(directory, names):
    return {n for n in names if n in excluded or n.startswith(('.env', '.playwright-artifacts-',
            '.vite')) or n == '.npmrc' or n.endswith('.tsbuildinfo')}

for name in ('apps/carbon-web', 'packages/contracts', 'specification',
             'implementation/contracts', 'tests/document-parsers/fixtures'):
    shutil.copytree(ROOT / name, COPY / name, ignore=ignore)
# The built contract package is an input, not rebuilt by this checkpoint.
shutil.copytree(ROOT / 'packages/contracts/dist', COPY / 'packages/contracts/dist')
shutil.copytree(ROOT / 'apps/carbon-web/validation/plan-native-fixtures-01', COPY / 'apps/carbon-web/validation/plan-native-fixtures-01')
files = sorted(p.relative_to(COPY) for p in COPY.rglob('*') if p.is_file())
before = {str(p): sha(ROOT / p) for p in files}
assert before == {str(p): sha(COPY / p) for p in files}
original_modules = ROOT / 'apps/carbon-web/node_modules'
modules = APP / 'node_modules'
modules.mkdir()
for entry in original_modules.iterdir():
    if entry.name.startswith(('.vite', '.cache')):
        continue
    if entry.name == '@building-carbon':
        (modules / entry.name).mkdir()
        for package in entry.iterdir():
            target = COPY / 'packages/contracts' if package.name == 'contracts' else package
            (modules / entry.name / package.name).symlink_to(target, target_is_directory=True)
    else:
        (modules / entry.name).symlink_to(entry, target_is_directory=entry.is_dir())
(COPY / 'packages/contracts/node_modules').symlink_to(ROOT / 'packages/contracts/node_modules', target_is_directory=True)
(BASE / 'temp').mkdir(mode=0o700)
env = dict(os.environ, CI='1', TMPDIR=str(BASE / 'temp'))
for key in ('BC_PHYSICAL_NATIVE_FIXTURE', 'BC_PV_NATIVE_DRIVER', 'BC_PV_NATIVE_PROOF'):
    env.pop(key, None)
dependency_paths = [Path(shutil.which('node')),
                    Path('/home/obohanec/.cache/ms-playwright/chromium-1217/chrome-linux64/chrome'),
                    original_modules / 'typescript/lib/_tsc.js',
                    original_modules / 'vite/dist/node/cli.js',
                    original_modules / '@playwright/test/cli.js']
dependencies = {str(p): sha(p) for p in dependency_paths if p.is_file()}
(BASE / 'source-manifest-before.json').write_text(json.dumps(before, indent=2) + '\n')
runs = []
error = None
unit = browser = None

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
    return result

try:
    with socket.socket() as probe:
        probe.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        probe.bind(('127.0.0.1', 5173))
    with ThreadPoolExecutor(max_workers=2) as pool:
        tasks = [pool.submit(run, 'typecheck', ['npm', 'run', 'typecheck'], 120),
                 pool.submit(run, 'unit', ['npm', 'run', 'test', '--', '--reporter=json',
                             '--outputFile=' + str(BASE / 'unit-vitest.json')], 240)]
        for task in tasks:
            task.result()
    unit = json.loads((BASE / 'unit-vitest.json').read_text())
    assert unit['numFailedTests'] == 0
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
    if unit is None and (BASE / 'unit-vitest.json').exists():
        unit = json.loads((BASE / 'unit-vitest.json').read_text())
    copied_after = {str(p): sha(COPY / p) for p in files}
    live_after = {str(p): sha(ROOT / p) for p in files}
    dependencies_after = {p: sha(p) for p in dependencies}
    stable = before == copied_after == live_after and dependencies == dependencies_after
    artifacts = {str(p.relative_to(BASE)): {'sha256': sha(p), 'bytes': p.stat().st_size}
                 for p in sorted((BASE / 'dist').rglob('*')) if p.is_file()}
    report = {'status': 'PASS' if error is None and stable else 'FAIL',
              'scope': 'Current frozen web: full unit/typecheck, unchanged95 Chromium software '
                       'UI fixtures including AVG, and production Vite build from a private source '
                       'copy. Actual C/API/worker500 is separately connected03; no deployment '
                       'or real OIDC/normative/10k average acceptance claimed.',
              'created_at': datetime.now(timezone.utc).isoformat(),
              'seconds': time.monotonic() - started, 'error': error,
              'source_copy': str(COPY), 'source_before': before,
              'copied_source_after': copied_after, 'live_source_after': live_after,
              'source_stable': stable, 'dependencies_before': dependencies,
              'dependencies_after': dependencies_after, 'runs': runs,
              'unit_stats': {k: unit[k] for k in ('numTotalTests', 'numPassedTests',
                             'numFailedTests', 'numPendingTests', 'numTotalTestSuites')} if unit else None,
              'browser_stats': browser['stats'] if browser else None,
              'build_file_count': len(artifacts),
              'build_bytes': sum(v['bytes'] for v in artifacts.values()),
              'build_artifacts': artifacts,
              'boundaries': ['Two existing optional native-fixture unit cases may remain pending '
                             'without their driver env; no new test is hidden or weakened',
                             'Node dependencies reuse installed pinned packages; compiled contracts '
                             'are copied and resolved within the private source tree',
                             'Transient Playwright traces stay in private HOME; only final '
                             'selected captures/manifests are portable evidence']}
    REPORT.write_text(json.dumps(report, indent=2) + '\n')
    (BASE / 'exit.json').write_text(json.dumps({'status': report['status'], 'error': error,
                                              'seconds': report['seconds']}) + '\n')
    print(json.dumps({'status': report['status'], 'error': error,
                      'unit': report['unit_stats'], 'browser': report['browser_stats'],
                      'build_file_count': len(artifacts)}), flush=True)
