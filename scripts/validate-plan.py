#!/usr/bin/env python3
"""Validate local document links, requirement/task coverage and evidence status."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parents[1]
FEATURE = ROOT / 'specs/001-generative-sample-manipulation'


def requirement_ids(text):
    result = set()
    for match in re.finditer(r'\b(FR|SR|SC)-(\d{3})(?:[–-](?:\1-)?(\d{3}))?', text):
        first, last = int(match[2]), int(match[3] or match[2])
        result.update(f'{match[1]}-{n:03}' for n in range(first, last + 1))
    return result


def check_links(paths):
    count = 0
    for path in paths:
        text = path.read_text()
        # Only Markdown links, not future implementation paths in code spans.
        for match in re.finditer(r'\[[^\]]*\]\((<[^>]+>|[^\s)]+)\)', text):
            target = unquote(match[1].strip('<>'))
            if re.match(r'[a-zA-Z]+:', target): continue
            filename, _, anchor = target.partition('#')
            destination = (path.parent / filename).resolve() if filename else path
            if not destination.exists(): raise ValueError(f'{path.relative_to(ROOT)}: missing link {target}')
            if anchor and destination.suffix == '.md':
                headings = re.findall(r'^#+\s+(.+?)\s*#*$', destination.read_text(), re.M)
                anchors = {re.sub(r'[^\w\- ]', '', h.lower()).replace(' ', '-') for h in headings}
                if anchor not in anchors: raise ValueError(f'{path.relative_to(ROOT)}: missing anchor {target}')
            count += 1
        if text and not text.endswith('\n'): raise ValueError(f'No final newline: {path}')
        if any(line.rstrip() != line for line in text.splitlines()): raise ValueError(f'Trailing whitespace: {path}')
        if len(re.findall(r'^```', text, re.M)) % 2: raise ValueError(f'Unbalanced code fence: {path}')
    return count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archive', type=Path, help='Audit a verified historical snapshot')
    args = parser.parse_args()
    try:
        paths = sorted(FEATURE.rglob('*.md')) + sorted((ROOT / 'docs').glob('*.md'))
        paths += [ROOT / name for name in ('README.md', 'AGENTS.md', 'licenses/THIRD_PARTY_NOTICES.md',
                                           'tests/fixtures/README.md')]
        paths += sorted((ROOT / 'tests/qualification').glob('*.md'))
        count = check_links(paths)
        expected = {f'{prefix}-{n:03}' for prefix, count in [('FR', 26), ('SR', 10), ('SC', 11)]
                    for n in range(1, count + 1)}
        missing = expected - requirement_ids((FEATURE / 'spec.md').read_text())
        if missing: raise ValueError(f'Missing product requirements: {sorted(missing)}')
        print(f'PASS {count} local links/anchors and 47 product requirements')
        if not args.archive:
            return 0
        archive = args.archive.resolve(strict=True)
        feature = archive / FEATURE.relative_to(ROOT)
        records = json.loads((archive / 'manifest.json').read_text())['files_size_sha256']

        def verified(path):
            size, digest = records[str(path.relative_to(archive))]
            data = path.read_bytes()
            if len(data) != size or hashlib.sha256(data).hexdigest() != digest:
                raise ValueError(f'Archive mismatch: {path}')
            return data.decode()

        tasks = verified(feature / 'tasks.md')
        for name in ('spec.md', 'tasks.md', 'validation.md'):
            missing = expected - requirement_ids(verified(feature / name))
            if missing: raise ValueError(f'{name} lacks requirements: {sorted(missing)}')
        entries = re.findall(r'^- \[([ Xx])\] (T\d{3}) (.+)$', tasks, re.M)
        if [x[1] for x in entries] != [f'T{n:03}' for n in range(1, 101)]:
            raise ValueError('Tasks must be ordered, unique T001–T100')
        trace = json.loads(verified(feature / 'task-traceability.json'))
        if set(trace['tasks']) != {e[1] for e in entries}: raise ValueError('Traceability misses tasks')
        suites = {f'A{n:02}' for n in range(1, 7)} | {'N01', 'L01', 'R01'}
        completed = 0
        for mark, task, description in entries:
            if not trace['tasks'][task] or set(trace['tasks'][task]) - suites:
                raise ValueError(f'Invalid suite ownership: {task}')
            if mark.lower() != 'x': continue
            completed += 1
            directory = archive / 'tests/qualification/evidence/automated' / task
            environment = json.loads(verified(directory / 'environment.json'))
            if environment.get('task') != task or environment.get('status') != 'PASS':
                raise ValueError(f'Completed {task} lacks matching PASS evidence')
            verified(directory / 'result.md')
        print(f'PASS 100 historical tasks and {completed} completed evidence records')
        return 0
    except (ValueError, OSError, KeyError) as error:
        print(f'FAIL {error}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
