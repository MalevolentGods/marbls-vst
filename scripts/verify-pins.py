#!/usr/bin/env python3
"""Verify vendored source pins and provisioned fixture inputs without fetching."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]


def sha(path):
    digest = hashlib.sha256()
    with path.open('rb') as stream:
        while data := stream.read(1024 * 1024): digest.update(data)
    return digest.hexdigest()


def local(root, relative):
    path = Path(relative)
    if path.is_absolute() or '..' in path.parts:
        raise ValueError(f'Invalid relative path: {relative}')
    candidate = root / path
    if candidate.is_symlink() or not candidate.resolve().is_relative_to(root.resolve()):
        raise ValueError(f'Redirected path: {candidate}')
    return candidate


def check_file(path, expected, size=None):
    if not path.is_file(): raise ValueError(f'Missing input: {path}')
    if sha(path) != expected: raise ValueError(f'Hash mismatch: {path}')
    if size is not None and path.stat().st_size != size:
        raise ValueError(f'Size mismatch: {path}')


def verify_sources(root, manifest, cmake):
    seen = set()
    component_roots = []
    for component in manifest['components']:
        revision = component['revision']
        name = component['name'].upper().replace(' ', '_').replace('-', '_').replace('.', '_')
        match = re.search(r'set\(MARBLS_PIN_' + name + r' "([a-f0-9]{40})"\)', cmake)
        if not match or match[1] != revision:
            raise ValueError(f'CMake revision differs: {component["name"]}')
        directory = local(root, component['root'])
        component_roots.append(directory)
        records = component['files']
        canonical = json.dumps(records, sort_keys=True, separators=(',', ':')).encode()
        if hashlib.sha256(canonical).hexdigest() != component['tree_sha256']:
            raise ValueError(f'Inventory hash differs: {component["name"]}')
        for record in records:
            path = local(directory, record['path'])
            if path in seen: raise ValueError(f'Duplicate inventory path: {path}')
            seen.add(path)
            check_file(path, record['sha256'], record['bytes'])
            if sys.platform != "win32" and bool(path.stat().st_mode & 0o111) != record['executable']:
                raise ValueError(f'Executable mode differs: {path}')
    # Include unlisted source files in the audit; nested SDK submodule roots are
    # already included in the global inventory and are not treated as extras.
    actual = {p for directory in component_roots for p in directory.rglob('*') if p.is_file()}
    extras = actual - seen
    if extras: raise ValueError(f'Unrecorded vendored files: {sorted(map(str, extras))[:5]}')
    return len(seen)


def verify_fixtures(root, *, metadata_only=False, routine=False):
    directory = root / 'tests/fixtures'
    manifest = json.loads((directory / 'manifest.json').read_text())
    toolchain = json.loads((directory / manifest['toolchain']).read_text())
    check_file(directory / manifest['toolchain'], manifest['toolchain_sha256'])
    if toolchain['verified_fingerprint'] != 'FCF986EA15E6E293A5644F10B4322F04D67658D8':
        raise ValueError('Wrong FFmpeg release signing fingerprint')
    if toolchain['version'] != '9.1': raise ValueError('Wrong independent decoder version')
    for patch in toolchain.get('local_patches', []):
        check_file(local(root, patch['path']), patch['sha256'])
    names = set()
    for fixture in manifest['fixtures']:
        if fixture['id'] in names: raise ValueError(f'Duplicate fixture: {fixture["id"]}')
        names.add(fixture['id'])
        if fixture['expected'] not in ('accept', 'reject', 'reject_source_size', 'reject_duration'):
            raise ValueError(f'Unknown expectation: {fixture["id"]}')
        if fixture['runtime_acceptance'] != 'PENDING':
            raise ValueError('Fixture generation cannot claim runtime acceptance')
        if fixture['expected'] == 'accept' and 'oracle_sha256' not in fixture:
            raise ValueError(f'Missing independent oracle: {fixture["id"]}')
        path = local(directory, fixture['file'])
        if routine and fixture['id'] == 'owned-reflections-30s':
            continue
        if not metadata_only:
            check_file(path, fixture['sha256'], fixture['bytes'])
            if 'oracle_sha256' in fixture:
                oracle = local(directory, fixture['oracle_file'])
                check_file(oracle, fixture['oracle_sha256'], fixture['oracle_frames'] * fixture['channels'] * 8)
                raw = fixture.get('trim', {}).get('vorbis_fixed_granule')
                if raw:
                    check_file(local(directory, raw['raw_file']), raw['raw_sha256'],
                               raw['raw_frames'] * fixture['channels'] * 8)
    if not metadata_only:
        for binary in toolchain['binaries'].values():
            check_file(local(root, binary['path']), binary['sha256'])
        for binary in toolchain['encoder_dependencies']:
            check_file(Path(binary['path']), binary['sha256'])
    # Every currently declared deterministic valid combination needs a real file.
    import importlib.util
    spec = importlib.util.spec_from_file_location('fixture_recipes', directory / 'generate.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    required = {r['id'] for r in module.recipes()}
    for rate in module.RATES:
        for channels in (1, 2):
            for depth in (20, 32): required.add(f'M4A-alac-{rate}-{channels}ch-{depth}bit')
    missing = required - names
    if missing: raise ValueError(f'Missing required fixture coverage: {sorted(missing)}')
    return len(names - {'owned-reflections-30s'} if routine else names)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sources-only', action='store_true', help='Do not check generated fixture storage')
    parser.add_argument('--metadata-only', action='store_true', help='Validate recipe coverage but skip binary/media hashes')
    parser.add_argument('--routine', action='store_true', help='Exclude the private recording from local regression checks')
    args = parser.parse_args()
    try:
        manifest = json.loads((ROOT / 'docs/source-manifest.json').read_text())
        count = verify_sources(ROOT, manifest, (ROOT / 'cmake/Dependencies.cmake').read_text())
        checks = "hashes" if sys.platform == "win32" else "hashes/modes"
        print(f'PASS {count} vendored source {checks} and exact CMake pins')
        if not args.sources_only:
            count = verify_fixtures(ROOT, metadata_only=args.metadata_only, routine=args.routine)
            print(f'PASS {count} fixture {"metadata/coverage only" if args.metadata_only else "identities, oracles and recipe coverage"}')
    except (ValueError, OSError, KeyError) as error:
        print(f'FAIL {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
