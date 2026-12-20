#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Stage a verified development candidate and matching build sources locally."""
import argparse
import os
import gzip
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile

ROOT = Path(__file__).resolve().parents[1]
RECEIPT = Path(os.environ.get('MARBLS_EVIDENCE', ROOT / 'tests/qualification/evidence')) / 'automated/T097'
ROOT_FILES = {'README.md', 'LICENSE', 'CMakeLists.txt', 'CMakePresets.json', 'Makefile'}
README_IMAGES = {'docs/screenshots/explore.png', 'docs/screenshots/details.png'}
TREES = {'src', 'cmake', 'scripts', 'docs', 'licenses', 'third_party', 'tests'}


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def include(path):
    if path.as_posix() in ROOT_FILES or path.as_posix() in README_IMAGES:
        return True
    if path.parts[0] not in TREES:
        return False
    if path.parts[0] == 'tests':
        if path.parts[1] == 'fixtures':
            if len(path.parts) == 4 and path.parts[2] == 'regression':
                return path.suffix in {'.bin', '.gz', '.json', '.xml', '.f32', '.m4a', '.ogg', '.opus', '.mp4'}
            if len(path.parts) == 4:
                return path.parts[2] == 'patches' and path.suffix == '.patch'
            return len(path.parts) == 3 and (
                path.name in {'manifest.json', 'toolchain.json', 'README.md',
                              'state-v1-polyphony.bin', 'state-v2-beat-trigger.bin', 'LiveTempo.inc'}
                or path.suffix == '.py')
        if path.parts[1:3] == ('qualification', 'evidence') or 'generated' in path.parts:
            return False
    return (path.parts[0] in {'third_party', 'licenses'} or
            path.suffix in {'.cpp', '.h', '.mm', '.inc', '.py', '.md', '.json',
                            '.patch', '.cmake', '.in', '.txt'})


def git(*args):
    return subprocess.check_output(['git', *args], cwd=ROOT).decode()


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2, sort_keys=True) + '\n')


def validate_candidate(files, executable_sha256, optimized=False, tempo=False, prepared=False, marbls=False, presets=False):
    if presets:
        data = (RECEIPT.parent / 'T101/inputs.json').read_bytes()
        checksum = hashlib.sha256(data).hexdigest()
        if checksum != 'e0865494d861805941fd6dc1680a56de1dce26b56a4bd2f66102637b8cdd69df':
            raise ValueError('Preset bank inventory mismatch')
        env = json.loads(data)
        inputs = env['inputs']
        expected = env['candidate_sha256']
        metadata = {'preset_bank_sha256': checksum, 'listening': 'PENDING', 'native': 'PENDING'}
    elif marbls:
        data = (RECEIPT.parent / 'T100/editor-fit/inputs.json').read_bytes()
        checksum = hashlib.sha256(data).hexdigest()
        if checksum != '3b778defc99449b30fb64710b5263b26a13604aa7480186d3d4170a52c0a4332':
            raise ValueError('MARBLS candidate inventory mismatch')
        env = json.loads(data)
        inputs = env['inputs']
        expected = env['candidate_sha256']
        metadata = {'marbls_sha256': checksum, 'listening': 'PENDING', 'native': 'PENDING'}
    elif prepared:
        data = (RECEIPT.parent / 'T100/recheck-e76c6eea/inputs.json').read_bytes()
        checksum = hashlib.sha256(data).hexdigest()
        if checksum != '2456c9b81ecb2b8b339f7520584fbf6cd5f42bad2579c8a850b69e450bc27b3a':
            raise ValueError('Prepared candidate inventory mismatch')
        env = json.loads(data)
        inputs = env['inputs']
        expected = env['candidate_sha256']
        metadata = {'prepared_sha256': checksum, 'listening': 'PENDING', 'native': 'PENDING'}
    elif optimized or tempo:
        receipt = RECEIPT.parent / 'T100/recheck-20261215/environment.json'
        data = receipt.read_bytes()
        checksum = hashlib.sha256(data).hexdigest()
        if checksum != 'aa16eaf62ddf5c58b378aab1965f9fba7a40607c853b9db7115909f481b789c8':
            raise ValueError('Optimized recheck inventory mismatch')
        env = json.loads(data)
        inputs = env['inputs']
        expected = env['products']['build/release/MalevolentMucs.vst3/Contents/MacOS/MalevolentMucs']
        metadata = {'recheck_sha256': checksum, 'listening': 'PENDING'}
        if tempo:
            # Only the adapter changed among the 99 pinned build inputs.
            data = (receipt.parents[1] / 'tempo-continuity/environment.json').read_bytes()
            checksum = hashlib.sha256(data).hexdigest()
            if checksum != '0ae3a975080ed9aeb72dd80504e14defd714bd4f249735e9ad5536d6d46c6ce1':
                raise ValueError('Tempo recheck inventory mismatch')
            updated = json.loads(data)['sha256']
            for name in ('src/plugin/Vst3Processor.cpp', 'tests/fixtures/LiveTempo.inc',
                         'tests/integration/BeatTriggerTests.cpp'):
                inputs[name] = updated[name]
            expected = updated['build/release/MalevolentMucs.vst3/Contents/MacOS/MalevolentMucs']
            metadata.update(tempo_sha256=checksum, native='PENDING')
    else:
        env = json.loads((RECEIPT / 'environment.json').read_text())
        data = (RECEIPT / 'paused-retest-20261215/sources.json').read_bytes()
        checksum = hashlib.sha256(data).hexdigest()
        if checksum != env['source_inventory_sha256']:
            raise ValueError('Listening input inventory mismatch')
        inputs = json.loads(data)
        expected = env['candidate_sha256']
        metadata = {'listening_inputs_sha256': checksum}
    if executable_sha256 != expected:
        raise ValueError('Unexpected candidate')
    if any(files.get(name) != sha for name, sha in inputs.items()):
        raise ValueError('Build inputs differ from candidate receipt')
    if {n for n in files if n.startswith('src/')} != {n for n in inputs if n.startswith('src/')}:
        raise ValueError('Source set differs from candidate receipt')
    return metadata


def stage(out, optimized=False, tempo=False, prepared=False, marbls=False, presets=False):
    marbls = marbls or presets
    subprocess.run([sys.executable, 'scripts/verify-pins.py', '--metadata-only'],
                   cwd=ROOT, check=True)
    base = git('rev-parse', 'HEAD').strip()
    original = {}
    for row in git('ls-tree', '-r', '-z', base).strip('\0').split('\0'):
        metadata, name = row.split('\t', 1)
        if include(Path(name)):
            mode, _, oid = metadata.split()
            original[name] = (mode, oid)

    names = git('ls-files', '-z', '--cached', '--others', '--exclude-standard')
    files = {}
    changes = {}
    for name in sorted(set(names.strip('\0').split('\0'))):
        path = ROOT / name
        if not include(Path(name)):
            continue
        if path.resolve() != path:
            raise ValueError(f'Redirected source: {name}')
        if not path.exists():
            continue
        data = path.read_bytes()
        files[name] = hashlib.sha256(data).hexdigest()
        mode = '100755' if path.stat().st_mode & 0o111 else '100644'
        oid = hashlib.sha1(f'blob {len(data)}\0'.encode() + data).hexdigest()
        if original.get(name) != (mode, oid):
            changes[name] = 'modified' if name in original else 'added'
    for name in original.keys() - files.keys():
        changes[name] = 'deleted'
    out.mkdir(parents=True, exist_ok=False)
    product = 'MARBLS' if marbls else 'MalevolentMucs'
    executable = 'Contents/MacOS/' + product
    contents = {'Contents/Info.plist', executable, 'Contents/_CodeSignature/CodeResources'}
    if marbls:
        contents.add('Contents/PkgInfo')
    bundle = out / (product + '.vst3')
    shutil.copytree(ROOT / 'build/release' / bundle.name, bundle, symlinks=True)
    entries = list(bundle.rglob('*'))
    if any(p.is_symlink() for p in entries) or {
            str(p.relative_to(bundle)) for p in entries if p.is_file()} != contents:
        raise ValueError('Unexpected bundle contents')
    if marbls and (bundle / 'Contents/PkgInfo').read_bytes() != b'BNDL????':
        raise ValueError('Invalid Finder package marker')
    binary = {name: digest(bundle / name) for name in contents}
    metadata = validate_candidate(files, binary[executable],
                                  optimized=optimized, tempo=tempo, prepared=prepared, marbls=marbls, presets=presets)
    subprocess.run(['codesign', '--verify', '--deep', '--strict', bundle], check=True)
    signature = subprocess.check_output(['codesign', '-dv', '--verbose=4', bundle],
                                        stderr=subprocess.STDOUT).decode()
    archive = out / 'source.tar.gz'
    with (archive.open('xb') as raw,
          gzip.GzipFile(fileobj=raw, mode='wb', compresslevel=5, mtime=0) as compressed,
          tarfile.open(fileobj=compressed, mode='w') as tar):
        for name in files:
            info = tar.gettarinfo(str(ROOT / name), arcname=name)
            info.mode = 0o755 if info.mode & 0o111 else 0o644
            info.uid = info.gid = info.mtime = 0
            info.uname = info.gname = ''
            with (ROOT / name).open('rb') as stream:
                tar.addfile(info, stream)
    with tarfile.open(archive) as tar:
        for name in files:
            item = tar.next()
            if not item or not item.isfile() or item.name != name or hashlib.file_digest(
                    tar.extractfile(item), 'sha256').hexdigest() != files[name]:
                raise ValueError(f'Archive mismatch: {name}')
        if tar.next():
            raise ValueError('Unexpected archive entries')
    inventory = out / 'files.json'
    write_json(inventory, files)
    write_json(out / 'manifest.json', {
        'scope': 'Local development staging only', 'base': base,
        'changes_in_source_scope': changes, 'bundle_sha256': binary,
        'signature': [s for s in signature.splitlines() if not s.startswith('Executable=')],
        'archive_sha256': digest(archive), 'inventory_sha256': digest(inventory),
        'file_count': len(files), **metadata,
        'dependencies_sha256': files['docs/source-manifest.json'],
        'notices_sha256': files['licenses/THIRD_PARTY_NOTICES.md'],
        'rebuild': 'make plugin PRESET=release', 'toolchain': 'docs/DEVELOPMENT.md'})


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('destination', type=Path)
    builds = parser.add_mutually_exclusive_group()
    builds.add_argument('--presets', action='store_true',
                        help='Stage the T101 MARBLS factory bank with its synthesis recipes.')
    builds.add_argument('--marbls', action='store_true',
                        help='Stage the MARBLS Finder bundle using its own source and executable receipt.')
    builds.add_argument('--prepared', action='store_true',
                        help='Use the e76c6eea sinc preparation receipt. Native and listening gates remain pending.')
    builds.add_argument('--tempo', action='store_true',
                        help='Use the tempo correction receipt. Native checks and listening remain pending.')
    builds.add_argument('--optimized', action='store_true',
                        help='Use the T100 optimized recheck receipt. Listening remains pending.')
    args = parser.parse_args()
    stage(args.destination.resolve(), optimized=args.optimized, tempo=args.tempo, prepared=args.prepared, marbls=args.marbls, presets=args.presets)
