#!/usr/bin/python3
"""Bounded local PDF preparation. Invoked by the authenticated native job worker.

No API credentials, database, remote URL or caller-selected executable. The
native parent owns source access, lease fencing and publication. Atomic stage
files permit reuse after process interruption. Cloud inference is disabled.
"""
import base64
import hashlib
import json
import os
import resource
from pathlib import Path
import subprocess
import sys
import uuid
from PIL import Image


def sha(data): return hashlib.sha256(data).hexdigest()
def encoded(value): return json.dumps(value, ensure_ascii=False, separators=(',', ':')).encode()
def write(path, value):
    data = encoded(value)
    if len(data) > 8 * 1024 * 1024: raise ValueError('WORKBENCH_OUTPUT_BOUND')
    temporary = path.with_suffix('.partial')
    with temporary.open('wb') as out:
        out.write(data); out.flush(); os.fsync(out.fileno())
    temporary.replace(path)


def main():
    work = Path(sys.argv[1]); pin = json.loads((work / 'request.json').read_text())
    source = work / 'source.pdf'
    digest = sha(source.read_bytes())
    if digest != pin['source_hash']: raise ValueError('WORKBENCH_SOURCE_PIN_MISMATCH')
    binary, node = os.environ['BC_WORKBENCH_AI_BINARY'], os.environ['BC_WORKBENCH_NODE']
    helper = Path(__file__).resolve().parents[1] / 'carbon-web/tools/workbench_pdf.mjs'
    # Include actual parser code and native binary in every cache identity.
    sources = [Path(__file__), helper, Path(binary),
               helper.parents[1] / 'src/domain/workbenchDocuments.ts',
               helper.parents[1] / 'package-lock.json'] + list((helper.parents[1] / 'src/domain').glob('epd*.ts'))
    revision = sha(b''.join(sha(p.read_bytes()).encode() for p in sorted(sources)))
    env = {k: os.environ[k] for k in ('PATH', 'LD_LIBRARY_PATH') if k in os.environ}
    env['BC_AI_ALLOW_CLOUD'] = '0'; env['OLLAMA_NO_CLOUD'] = '1'
    model = 'carbon-minicpm-ocr:latest'
    stages = []

    def run(argv, value=None, timeout=120):
        def limits():
            resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
            resource.setrlimit(resource.RLIMIT_CPU, (120, 120))
            resource.setrlimit(resource.RLIMIT_FSIZE, (32 * 1024 * 1024, 32 * 1024 * 1024))
            # Node reserves substantial virtual address space; its JS heap is
            # bounded separately. Poppler/native helpers get a smaller cap.
            # Instrumented native development builds reserve ASan shadow space;
            # their request/response allocations have native byte limits.
            if argv[0] not in (node, binary):
                resource.setrlimit(resource.RLIMIT_AS, (4 * 1024**3, 4 * 1024**3))
        if argv[0] == node: argv = [node, '--max-old-space-size=512', *argv[1:]]
        result = subprocess.run(argv, input=encoded(value) if value is not None else None,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env,
                                timeout=timeout, check=False, preexec_fn=limits)
        if result.returncode: raise ValueError('WORKBENCH_LOCAL_PROCESS_FAILED')
        if len(result.stdout) > 8 * 1024 * 1024: raise ValueError('WORKBENCH_OUTPUT_BOUND')
        return result.stdout

    def stage(name, request, argv, timeout):
        path = work / (name + '.json')
        identity = sha(encoded({'source': digest, 'revision': revision, 'request': request}))
        if path.exists():
            saved = json.loads(path.read_text())
            if saved.get('identity') == identity:
                saved['request'] = {k: v for k, v in saved['request'].items() if k != 'png_base64'}
                stages.append(saved); return saved
        # Persist the attempt before calling. Repeats are allowed only for this
        # local-only worker; there is no paid-provider retry path.
        attempt = {'identity': identity, 'attempt_id': str(uuid.uuid4()), 'request': request}
        write(work / (name + '.attempt.json'), attempt)
        result = json.loads(run(argv, request, timeout))
        saved = {**attempt, 'result_id': str(uuid.uuid4()), 'result': result}
        write(path, saved)
        saved['request'] = {k: v for k, v in saved['request'].items() if k != 'png_base64'}
        stages.append(saved)
        return saved

    info = run(['/usr/bin/pdfinfo', str(source)], timeout=20).decode()
    count = int(next(line.split(':')[1] for line in info.splitlines() if line.startswith('Pages:')))
    if not 0 < count <= 40: raise ValueError('WORKBENCH_PAGE_BOUND')
    observations = []
    for page in range(count):
        write(work / 'progress.json', {'stage': 'layout', 'completed': page, 'total': count})
        prefix = work / f'page-{page:02d}'
        run(['/usr/bin/pdftoppm', '-f', str(page + 1), '-l', str(page + 1), '-scale-to', '3000', '-singlefile', '-png', str(source), str(prefix)], timeout=45)
        raw = prefix.with_suffix('.png').read_bytes()
        if len(raw) > 8 * 1024 * 1024: raise ValueError('WORKBENCH_IMAGE_BOUND')
        layout = stage(f'layout-{page:02d}', {'png_base64': base64.b64encode(raw).decode(), 'timeout_ms': 60000}, [binary, 'layout'], 65)
        with Image.open(prefix.with_suffix('.png')) as image:
            boxes = json.loads(run([node, '--experimental-strip-types', str(helper), 'layout'], {'text': layout['result']['text'], 'width': image.width, 'height': image.height, 'hash': sha(raw)}, 20))
            if len(observations) + len(boxes) > 80: raise ValueError('WORKBENCH_TABLE_BOUND')
            for index, box in enumerate(boxes):
                write(work / 'progress.json', {'stage': 'ocr', 'completed': page, 'total': count})
                crop = work / f'crop-{page:02d}-{index:02d}.png'
                image.crop((box['x'], box['y'], box['x'] + box['width'], box['y'] + box['height'])).save(crop)
                cropped = crop.read_bytes()
                if len(cropped) > 8 * 1024 * 1024: raise ValueError('WORKBENCH_IMAGE_BOUND')
                request = {'provider': 'ollama', 'model': model, 'system': '', 'text': 'Table Recognition:', 'png_base64': base64.b64encode(cropped).decode(), 'max_output_tokens': 8192, 'context_tokens': 16384, 'timeout_ms': 115000}
                ocr = stage(f'ocr-{page:02d}-{index:02d}', request, [binary, 'infer'], 120)
                output = ocr['result']
                if output.get('actual_model') != model or len(output.get('preflight_local_model_digest', '')) != 64: raise ValueError('WORKBENCH_LOCAL_MODEL_PROOF')
                parsed = json.loads(run([node, '--experimental-strip-types', str(helper), 'table'], {'text': output['text']}, 20))
                observations.append({'pageIndex': page, 'imageWidth': image.width, 'imageHeight': image.height, 'box': box, 'layoutAttemptId': layout['attempt_id'], 'layoutResultId': layout['result_id'], 'ocrAttemptId': ocr['attempt_id'], 'ocrResultId': ocr['result_id'], 'model': model, 'modelDigest': output['preflight_local_model_digest'], 'pngSha256': sha(cropped), 'sourceHash': digest, **{k: parsed[k] for k in ('cells', 'issues', 'qualifiedCells', 'componentChecks')}})
                crop.unlink()
        prefix.with_suffix('.png').unlink()
    write(work / 'progress.json', {'stage': 'checking', 'completed': count, 'total': count})
    result = json.loads(run([node, '--experimental-strip-types', str(helper), 'ground', str(source), digest], {'observations': observations}, 60))
    # Image request bytes are private checkpoints; the result retains their
    # hashes and immutable attempt/result identity rather than duplicating PNGs.
    audit = [{**s, 'request': {k: v for k, v in s['request'].items() if k != 'png_base64'}} for s in stages]
    write(work / 'result.json', {**result, 'version': 1, 'source_artifact_id': pin['source_artifact_id'], 'source_hash': digest, 'job_id': pin['job_id'], 'candidate_only': True, 'cloud_calls': 0, 'processor_revision': revision, 'observations': observations, 'audit': audit})


if __name__ == '__main__':
    try: main()
    except Exception as error:
        # Provider stderr and document text never become server log output.
        print(type(error).__name__, file=sys.stderr)
        sys.exit(1)
