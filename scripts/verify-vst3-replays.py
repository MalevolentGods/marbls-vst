#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Reject incomplete T088 rate shards; index only a complete verified replay set."""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import sys

RATES = (44100, 48000, 88200, 96000, 176400, 192000)
PARTITIONS = {1, 7, 64, 128, 257, 512, 1024, 4096, 65536, 0}
ROOT = Path(__file__).resolve().parents[1]


def require(condition, message):
    if not condition:
        raise ValueError(message)


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify(directory):
    identity = json.loads((directory / 'source-identity.json').read_text())
    for name, expected in identity['files'].items():
        require(sha256(ROOT / name) == expected, f'Changed qualification input: {name}')
    require(sha256(ROOT / identity['executable']) == identity['executable_sha256'],
            'Qualification executable has changed')
    files, maximum, comparisons = {}, 0.0, 0
    for rate in RATES:
        grouped = (directory / f'rate-{rate}').is_dir()
        shards = [directory / f'rate-{rate}'] if grouped else [directory / f'rate-{rate}-trial-{trial}' for trial in range(10)]
        rows = []
        for shard in shards:
            log = directory / f'{shard.name}.log'
            text = log.read_text()
            require(('PASS captured 16-bar SDK replay qualification' in text or
                     'PASS ten captured 16-bar SDK replays per rate' in text) and 'FAIL ' not in text,
                    f'{shard.name}: suite has not completed successfully')
            with (shard / 'summary.csv').open(newline='') as stream:
                rows.extend(csv.DictReader(stream))
            with (shard / 'overload.csv').open(newline='') as stream:
                pressure = list(csv.DictReader(stream))
            require(len(pressure) == 1, f'{shard.name}: missing separate overload run')
            row = pressure[0]
            require(int(row['rate']) == rate and int(row['dropped']) > 0 and
                    int(row['events']) > int(row['dropped']) and 0 < float(row['peak']) <= 1 and
                    row['generator_progression'] == 'exact' and int(row['event_error_samples']) == 0,
                    f'{shard.name}: overload safety/progression failed')
            for path in sorted(shard.iterdir()):
                require(path.is_file(), f'Unexpected directory in shard: {path}')
                files[str(path.relative_to(directory))] = sha256(path)
            files[log.name] = sha256(log)
        require(len(rows) == 100, f'{rate}: expected 100 comparisons')
        for trial in range(10):
            shard = shards[0] if grouped else shards[trial]
            selected = [row for row in rows if int(row['trial']) == trial]
            require(len(selected) == 10 and {int(row['partition']) for row in selected} == PARTITIONS,
                    f'{rate}/{trial}: partition coverage differs')
            stem = f'r{rate}-trial{trial}'
            with (shard / f'{stem}-events.csv').open(newline='') as stream:
                events = list(csv.DictReader(stream))
            require(events and all(int(event['admission']) == 0 for event in events),
                    f'{rate}/{trial}: baseline is empty or exceeds capacity')
            require((shard / f'{stem}.state').stat().st_size > 0, f'{stem}: missing saved state')
            digest = (shard / f'{stem}-audio.sha256').read_text().strip()
            require(len(digest) == 64 and all(c in '0123456789abcdef' for c in digest),
                    f'{stem}: invalid audio digest')
            for row in selected:
                error = float(row['max_audio_error'])
                require(int(row['rate']) == rate and int(row['frames']) == 32 * rate and
                        int(row['midi']) == trial % 2 and int(row['fresh']) == (trial >= 8) and
                        int(row['events']) == len(events) and int(row['event_error_samples']) == 0 and
                        math.isfinite(error) and 0 <= error <= 1e-5,
                        f'{stem}: failed or inconsistent comparison')
                maximum = max(maximum, error)
                comparisons += 1
    require(comparisons == 600, 'Expected 600 replay comparisons')
    return {'schema': 1, 'task': 'T088', 'status': 'PASS', 'rates': RATES,
            'trials': 60, 'comparisons': comparisons, 'event_error_samples': 0,
            'max_audio_error': maximum, 'source_identity_sha256': sha256(directory / 'source-identity.json'),
            'files': files, 'limitations': ['SDK correctness only; native Live, listening and performance remain separate.']}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--output', type=Path, help='Write a new manifest only after all checks pass')
    args = parser.parse_args()
    try:
        result = verify(args.directory.resolve())
        if args.output:
            with args.output.open('x') as stream:
                json.dump(result, stream, indent=2)
                stream.write('\n')
        print(f"PASS {result['trials']} captures, {result['comparisons']} comparisons, "
              f"exact events, max audio error {result['max_audio_error']:.17g}")
        return 0
    except (OSError, ValueError, KeyError) as error:
        print(f'FAIL {error}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
