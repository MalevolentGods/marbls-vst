#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Build the unchanged pinned SDK validator with the verified Release toolchain."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--jobs', type=int, default=8)
    args = parser.parse_args()
    if not 1 <= args.jobs <= 32:
        parser.error('--jobs must be 1..32')
    preset = next(p for p in json.loads((ROOT / 'CMakePresets.json').read_text())['configurePresets']
                  if p['name'] == 'release')
    environment = os.environ.copy()
    environment.update(preset['environment'])
    commands = []

    def run(command):
        commands.append(command)
        print(shlex.join(command), flush=True)
        subprocess.run(command, cwd=ROOT, env=environment, check=True)

    # The authoritative configuration verifies compiler/SDK/source pins before
    # its libraries can be reused by the standalone validator build.
    run(['cmake', '--preset', 'release'])
    run(['cmake', '--build', '--preset', 'release', '--parallel', str(args.jobs), '--target', 'sdk_hosting'])
    cache = {}
    for line in (ROOT / 'build/release/CMakeCache.txt').read_text().splitlines():
        match = re.match(r'([^/#][^:]*):[^=]+=(.*)', line)
        if match:
            cache[match[1]] = match[2]
    sdk = ROOT / 'third_party/vst3sdk'
    original = sdk / 'public.sdk/samples/vst-hosting/validator/CMakeLists.txt'
    match = re.search(r'set\(validator_sources\s+(.*?)\n\)', original.read_text(), re.S)
    if not match:
        raise ValueError('Pinned validator source list was not found')
    sources = []
    for token in match[1].split():
        path = Path(token.replace('${SDK_ROOT}', str(sdk)))
        if not path.is_absolute():
            path = original.parent / path
        if not path.is_file() or path.suffix not in ('.cpp', '.h'):
            raise ValueError(f'Unexpected validator source: {token}')
        sources.append(path)
    generated = ROOT / 'build/validator-source'
    output = ROOT / 'build/validator'
    generated.mkdir(exist_ok=True)

    def quoted(path):
        return '"' + str(path).replace('\\', '/').replace('"', '\\"') + '"'

    libraries = [ROOT / 'build/release' / f'lib{name}.a' for name in ['sdk_hosting', 'sdk_common', 'base', 'pluginterfaces']]
    cmake = '\n'.join([
        'cmake_minimum_required(VERSION 3.27.6)',
        'project(PinnedVst3Validator LANGUAGES C CXX OBJCXX)',
        'set(CMAKE_CXX_STANDARD 20)', 'set(CMAKE_CXX_STANDARD_REQUIRED ON)',
        'add_executable(validator\n  ' + '\n  '.join(map(quoted, sources)) + '\n)',
        'target_compile_definitions(validator PRIVATE RELEASE=1)',
        f'target_include_directories(validator PRIVATE {quoted(sdk)})',
        'target_link_libraries(validator PRIVATE ' + ' '.join(map(quoted, libraries)) +
        ' "-framework Cocoa" "-framework CoreFoundation")',
        'add_custom_command(TARGET validator POST_BUILD COMMAND /usr/bin/codesign --force --sign - --timestamp=none "$<TARGET_FILE:validator>" VERBATIM)',
        ''])
    (generated / 'CMakeLists.txt').write_text(cmake)
    options = [f'-D{key}={cache[key]}' for key in ['CMAKE_C_COMPILER', 'CMAKE_CXX_COMPILER',
               'CMAKE_OBJCXX_COMPILER', 'CMAKE_OSX_SYSROOT', 'CMAKE_OSX_ARCHITECTURES',
               'CMAKE_OSX_DEPLOYMENT_TARGET', 'CMAKE_MAKE_PROGRAM'] if key in cache]
    run(['cmake', '-S', str(generated), '-B', str(output), '-G', 'Unix Makefiles', '-DCMAKE_BUILD_TYPE=Release', *options])
    run(['cmake', '--build', str(output), '--parallel', str(args.jobs)])
    run([str(output / 'validator'), '-selftest'])
    files = sources + libraries + [original, generated / 'CMakeLists.txt', Path(__file__), output / 'validator']
    manifest = {'schema': 1, 'commands': commands, 'environment': preset['environment'],
                'files': {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in files},
                'limitations': ['Validator self-test only; run it separately against the actual final bundle.']}
    (output / 'build-manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(f'Built and self-tested {output / "validator"}', flush=True)


if __name__ == '__main__':
    main()
