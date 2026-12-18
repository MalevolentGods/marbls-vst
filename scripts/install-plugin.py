#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Install the selected local VST3 bundle using a verified staged replacement."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def verify(bundle):
    if not (bundle / 'Contents/MacOS/MARBLS').is_file():
        raise ValueError(f'Missing plugin executable: {bundle}')
    subprocess.run(['/usr/bin/codesign', '--verify', '--strict', str(bundle)], check=True)


def install(source, directory):
    source = source.resolve(strict=True)
    directory = directory.expanduser().resolve()
    # The two names share VST3 class IDs. Never overwrite a legacy installation.
    legacy = directory / 'MalevolentMucs.vst3'
    if legacy.exists() or legacy.is_symlink():
        raise ValueError(f'Close Live and move {legacy} outside the VST3 scan folders before installing MARBLS.')
    destination = directory / 'MARBLS.vst3'
    if destination == source or source in directory.parents or directory == source:
        raise ValueError('Install destination must be outside the source bundle')
    if destination.is_symlink() or (destination.exists() and not destination.is_dir()):
        raise ValueError(f'Install destination is not a regular bundle directory: {destination}')
    verify(source)
    directory.mkdir(parents=True, exist_ok=True)
    staging = Path(tempfile.mkdtemp(prefix='.MARBLS-install-', dir=directory))
    candidate = staging / 'MARBLS.vst3'
    previous = staging / 'previous.vst3'
    try:
        subprocess.run(['/usr/bin/ditto', str(source), str(candidate)], check=True)
        verify(candidate)
        if destination.exists():
            destination.rename(previous)
        try:
            candidate.rename(destination)
        except OSError:
            if previous.exists() and not destination.exists():
                previous.rename(destination)
            raise
    except Exception:
        # Retain the old bundle if rollback itself failed; never delete that copy.
        if previous.exists():
            print(f'Previous plugin retained at {previous}', file=sys.stderr)
        else:
            shutil.rmtree(staging)
        raise
    shutil.rmtree(staging)
    print(f'Installed {destination}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('directory', type=Path)
    args = parser.parse_args()
    try:
        install(args.source, args.directory)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f'Install failed: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
