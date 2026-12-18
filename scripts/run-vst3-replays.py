#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Run all 60 T088 captures in independent owned directories, retaining every log."""
import argparse
import concurrent.futures
import datetime
import hashlib
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
RATES = (192000, 176400, 96000, 88200, 48000, 44100)


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path, help='New evidence root; existing data is never overwritten')
    parser.add_argument('--binary', type=Path, default=ROOT / 'build/release/tests/vst3_offline_parity_tests')
    parser.add_argument('--jobs', type=int, choices=range(1, 9), default=6)
    args = parser.parse_args()
    directory, binary = args.directory.resolve(), args.binary.resolve(strict=True)
    directory.mkdir()  # Deliberately refuses an existing evidence root.
    files = sorted(p for group in ['src', 'cmake', 'tests/support'] for p in (ROOT / group).rglob('*') if p.is_file())
    files += [ROOT / name for name in ['CMakeLists.txt', 'CMakePresets.json', 'tests/CMakeLists.txt',
              'tests/render/Vst3OfflineParityTests.cpp', 'docs/source-manifest.json',
              'scripts/run-vst3-replays.py', 'scripts/verify-vst3-replays.py']]
    commands = [[str(binary), 'qualify', str(directory / f'rate-{rate}-trial-{trial}'), str(rate), str(trial)]
                for rate in RATES for trial in range(10)]
    identity = {'schema': 1, 'task': 'T088', 'status': 'PENDING',
                'recorded_at': datetime.datetime.now(datetime.timezone.utc).isoformat(),
                'source_revision': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
                'working_tree': 'uncommitted; exact file hashes below',
                'files': {str(p.relative_to(ROOT)): sha256(p) for p in files},
                'executable': str(binary.relative_to(ROOT)), 'executable_sha256': sha256(binary),
                'rates': sorted(RATES), 'trials_per_rate': 10, 'frames': '32*rate: 16 bars at 120 BPM in 4/4',
                'baseline_partition': 64, 'compared_partitions': [1, 7, 64, 128, 257, 512, 1024, 4096, 65536, 0],
                'variable_partition': '0 is seeded variable 1..257, with zero notifications',
                'alignment': 'same rendered start; exact event/frame equality; no fitted shift',
                'audio_tolerance': 1e-5, 'commands': commands, 'jobs': args.jobs,
                'limitations': ['Concurrent SDK correctness only; no native deadline, Live, freeze or listening claim.']}
    (directory / 'source-identity.json').write_text(json.dumps(identity, indent=2) + '\n')

    def run(command):
        name = Path(command[2]).name
        with (directory / f'{name}.log').open('x') as stream:
            return name, subprocess.run(command, cwd=ROOT, stdout=stream, stderr=subprocess.STDOUT).returncode

    failed = False
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        jobs = [pool.submit(run, command) for command in commands]
        for future in concurrent.futures.as_completed(jobs):
            if future.cancelled():
                continue
            name, result = future.result()
            print(f'{"FAIL" if result else "PASS"} {name} exit={result}', flush=True)
            if result:
                failed = True
                for pending in jobs:
                    pending.cancel()
    if failed:
        return 1
    return subprocess.run([sys.executable, str(ROOT / 'scripts/verify-vst3-replays.py'), str(directory),
                           '--output', str(directory / 'manifest.json')], cwd=ROOT).returncode


if __name__ == '__main__':
    sys.exit(main())
