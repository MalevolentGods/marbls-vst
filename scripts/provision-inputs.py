#!/usr/bin/env python3
"""Materialize the T001 pins from exact Git objects and downloaded source archives.

Never write to the input checkouts. Existing output must match byte-for-byte.
Builds use the resulting vendored files and require neither Git nor the network.
"""
import argparse
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import subprocess
import tarfile

ROOT = Path(__file__).resolve().parents[1]
COBBLES = 'fb418dbf1287099b7903ebc735a0676bbfc06a17'
EURORACK = 'f4cfa7697095a28d292bff758beb51deb49b5a86'
JUCE = '654bdbc7a9db0dae90849b44abe91f339e9f0768'
STMLIB = 'e3bd7c9cc00e4364166f9905c0509b6ffd0535ec'
SDK = '9fad9770f2ae8542ab1a548a68c1ad1ac690abe0'
SUBMODULES = {
    'base': ('vst3_base', '3d2e82f8e6bff59c1d8b7a27491a29c2286b5206'),
    'cmake': ('vst3_cmake', 'de6e54eeaaab35b7145f5c32c279b5e892146e04'),
    'pluginterfaces': ('vst3_pluginterfaces', '31d6eeba6daaa3e2a8bfbe3e7a90ca0b7fbfbc1c'),
    'public.sdk': ('vst3_public_sdk', 'a3911a4615dabbfdfd9d181ee26b05c70c289a95'),
}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def put(path, data, executable=False):
    path = ROOT / path
    if path.is_symlink():
        raise ValueError(f'Refusing symlink destination: {path}')
    if path.exists():
        if path.read_bytes() != data:
            raise ValueError(f'Existing content differs: {path}')
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    path.chmod(0o755 if executable else 0o644)


def archive_files(data, strip=0):
    files = {}
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:*') as archive:
        for member in archive.getmembers():
            if member.isdir() or member.type in (tarfile.XHDTYPE, tarfile.XGLTYPE):
                continue
            name = PurePosixPath(member.name)
            if name.is_absolute() or '..' in name.parts or not member.isfile():
                raise ValueError(f'Unsafe archive member: {member.name}')
            name = PurePosixPath(*name.parts[strip:]).as_posix()
            if name in files or name in ('', '.'):
                raise ValueError(f'Duplicate/empty member: {name}')
            files[name] = (archive.extractfile(member).read(), bool(member.mode & 0o111))
    return files


def git_files(checkout, revision, paths=()):
    data = subprocess.check_output(['git', '-C', str(checkout), 'archive', revision, *paths])
    return archive_files(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cobbles', type=Path, required=True)
    parser.add_argument('--eurorack', type=Path, required=True)
    parser.add_argument('--juce', type=Path, required=True)
    parser.add_argument('--archives', type=Path, required=True)
    args = parser.parse_args()
    components = []

    def install(name, destination, revision, origin, files, license_id, **extra):
        inventory = []
        for relative, (data, executable) in sorted(files.items()):
            put(Path(destination) / relative, data, executable)
            inventory.append({'path': relative, 'sha256': sha(data),
                              'executable': executable, 'bytes': len(data)})
        tree = sha(json.dumps(inventory, sort_keys=True, separators=(',', ':')).encode())
        components.append({'name': name, 'root': destination, 'revision': revision,
                           'origin': origin, 'license': license_id, 'tree_sha256': tree,
                           'files': inventory, **extra})

    production_paths = ['src/MarblesEngine.h', 'src/MarblesEngine.cpp', 'src/EngineState.h',
                        'src/FactoryScales.h', 'src/Sequencer.h', 'src/Sequencer.cpp',
                        'third_party/marbles', 'third_party/stmlib', 'LICENSE',
                        'THIRD_PARTY_NOTICES.md', 'docs/source-manifest.json',
                        'tests/Reference.cpp', 'tests/EngineTests.cpp']
    production = git_files(args.cobbles, COBBLES, production_paths)
    # Cross-check the sibling's upstream and production hashes before accepting it.
    inherited = json.loads(production['docs/source-manifest.json'][0])
    upstream = git_files(args.eurorack, EURORACK, ['marbles'])
    pristine_marbles = {}
    for item in inherited['marbles_files']:
        path = item['path']
        original = path.removeprefix('third_party/')
        assert sha(production[path][0]) == item['cobbles_sha256'], path
        assert sha(upstream[original][0]) == item['upstream_sha256'], original
        pristine_marbles[original.removeprefix('marbles/')] = upstream[original]
    install('cobbles-production', 'third_party/cobbles', COBBLES,
            'local:Cobbles-VST', production, 'AGPL-3.0-only AND MIT',
            role='unchanged production reference; Sequencer is reference-only')
    install('marbles-pristine', 'third_party/reference/marbles', EURORACK,
            'https://github.com/pichenettes/eurorack', pristine_marbles, 'MIT')
    install('JUCE', 'third_party/JUCE', JUCE,
            'https://github.com/juce-framework/JUCE', git_files(args.juce, JUCE),
            'AGPL-3.0-only route; bundled licenses in JUCE.spdx.json', version='9.0.6')
    archives = [('stmlib-pristine', 'third_party/reference/stmlib', 'stmlib', STMLIB,
                 'pichenettes', f'stmlib-{STMLIB}.tar.gz'),
                ('VST3 SDK', 'third_party/vst3sdk', 'vst3sdk', SDK,
                 'steinbergmedia', 'vst3sdk-9fad9770.tar.gz')]
    for path, (repo, revision) in SUBMODULES.items():
        archives.append((f'VST3 {path}', f'third_party/vst3sdk/{path}', repo, revision,
                         'steinbergmedia', f'{repo}-{revision}.tar.gz'))
    for name, destination, repo, revision, owner, filename in archives:
        data = (args.archives / filename).read_bytes()
        install(name, destination, revision, f'https://github.com/{owner}/{repo}',
                archive_files(data, 1), 'MIT', archive_sha256=sha(data),
                archive_url=f'https://codeload.github.com/{owner}/{repo}/tar.gz/{revision}')
    put('LICENSE', production['LICENSE'][0])
    # Verbatim copies make the selected route and dependency notices easy to review.
    notices = ['third_party/cobbles/LICENSE', 'third_party/cobbles/THIRD_PARTY_NOTICES.md',
               'third_party/reference/stmlib/LICENSE', 'third_party/JUCE/LICENSE.md',
               'third_party/JUCE/JUCE.spdx.json', 'third_party/vst3sdk/LICENSE.txt']
    for source in notices:
        put(Path('licenses') / source.removeprefix('third_party/'), (ROOT / source).read_bytes())
    manifest = {'schema': 1, 'selected_project_license': 'AGPL-3.0-only',
                'sdk_omissions': ['doc', 'tutorials', 'vstgui4'],
                'local_modifications_to_vendored_inputs': [], 'components': components}
    put('docs/source-manifest.json', (json.dumps(manifest, indent=2) + '\n').encode())
    print(f'Provisioned {sum(len(c["files"]) for c in components)} files in '
          f'{len(components)} pinned components; no input checkout modified.')


if __name__ == '__main__':
    main()
