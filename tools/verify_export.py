#!/usr/bin/env python3
"""Check export integrity and its explicit payload boundary, without live services."""
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / 'provenance/source-manifest.json'


def main():
    manifest = json.loads(MANIFEST.read_text())
    expected = {}
    for item in manifest['files']:
        rel = Path(item['path'])
        if rel.is_absolute() or '..' in rel.parts or rel.parts[0] != 'source':
            raise ValueError(f'Invalid source path: {rel}')
        if rel.as_posix() in expected:
            raise ValueError(f'Duplicate source path: {rel}')
        expected[rel.as_posix()] = item['sha256']
    excluded_parts = {'node_modules', 'dist', '__pycache__'}
    actual = {
        p.relative_to(ROOT).as_posix(): p
        for p in (ROOT / 'source').rglob('*')
        if p.is_file() and not excluded_parts.intersection(p.relative_to(ROOT).parts)
    }
    errors = []
    for path in sorted(expected.keys() - actual.keys()):
        errors.append(f'Missing source file: {path}')
    for path in sorted(actual.keys() - expected.keys()):
        errors.append(f'Unmanifested source file: {path}')
    for path in sorted(expected.keys() & actual.keys()):
        if actual[path].is_symlink():
            errors.append(f'Source symlink: {path}')
        elif hashlib.sha256(actual[path].read_bytes()).hexdigest() != expected[path]:
            errors.append(f'Source hash mismatch: {path}')
    forbidden_suffixes = {'.ifc', '.ifczip', '.xlsx', '.xls', '.pdf', '.pem', '.key', '.sqlite', '.db'}
    for path, file in actual.items():
        if file.suffix.lower() in forbidden_suffixes or file.name.startswith('.env'):
            errors.append(f'Excluded payload type: {path}')
    for excluded in ('source/apps/demo', 'source/apps/varcna-hisa', '.env'):
        if (ROOT / excluded).exists():
            errors.append(f'Excluded export path exists: {excluded}')
    if errors:
        print('\n'.join(errors), file=sys.stderr)
        return 1
    print(f'PASS: {len(expected)} source files match their manifest; excluded payload boundary checked.')
    print('This integrity check is separate from secret scanning and domain acceptance.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
