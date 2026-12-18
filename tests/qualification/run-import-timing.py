#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Measure the real processor-owned worker implementation on the pinned fixture corpus."""
import argparse
import datetime
import hashlib
import json
from pathlib import Path
import platform
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / 'tests/fixtures'


def digest(path):
    result = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            result.update(block)
    return result.hexdigest()


def workloads(fixtures):
    normal, = [f for f in fixtures if f['id'] == 'owned-reflections-30s']
    if (normal['codec'], normal['rate'], normal['channels'], normal['oracle_frames'],
            normal['expected']) != ('pcm', 48000, 2, 30 * 48000, 'accept'):
        raise ValueError('Expected 30 seconds of stereo 48 kHz PCM')
    boundaries = [f for f in fixtures if f.get('sparse')]
    expected = {}
    for extra in (0, 1):
        for track in ('audio', 'video'):
            size = 2**31 + extra
            expected[f'boundary-{size}-{track}'] = {
                'bytes': size, 'expected': 'reject_source_size' if extra else 'accept'}
        for rate in (48000, 192000):
            frames = 300 * rate + extra
            expected[f'pcm-duration-{rate}-{frames}'] = {
                'rate': rate, 'channels': 2, 'oracle_frames': frames,
                'expected': 'reject_duration' if extra else 'accept'}
    if len(boundaries) != len(expected) or {f['id'] for f in boundaries} != expected.keys():
        raise ValueError('Incomplete or unexpected size and duration boundaries')
    for row in boundaries:
        if any(row[key] != value for key, value in expected[row['id']].items()):
            raise ValueError(f"Changed import boundary: {row['id']}")
    return [(normal, 2)] * 3 + [(row, 30) for row in boundaries]


def matches(row, observed, deadline):
    # ImportQualification.cpp writes the numeric ImportError and ImportStage values.
    errors = {'accept': 0, 'reject_source_size': 5, 'reject_duration': 6}
    ready = row['expected'] == 'accept'
    return (observed['pass'] is True and observed['source'] == str(FIXTURES / row['file'])
            and observed['expected'] == row['expected'] and observed['deadline_seconds'] == deadline
            and observed['source_bytes'] == row['bytes'] and observed['error'] == errors[row['expected']]
            and observed['stage'] == (11 if ready else 13)
            and observed['decoded_frames'] == (row['oracle_frames'] if ready else 0)
            and observed['hashed_bytes'] == (2 * row['bytes'] if ready else 0)
            and 0 <= observed['maximum_read_bytes'] <= 65536
            and 0 <= observed['ack_ns'] <= 100_000_000
            and observed['ack_ns'] <= observed['request_to_observed_ready_or_rejection_ns'] <= deadline * 10**9)


def main(output):
    binary = ROOT / 'build/release/tests/import_qualification'
    manifest = json.loads((FIXTURES / 'manifest.json').read_text())
    rows = workloads(manifest['fixtures'])
    output.mkdir(parents=True)
    report = {
        'recorded_at': datetime.datetime.now(datetime.timezone.utc).isoformat(),
        'platform': platform.platform(), 'architecture': platform.machine(),
        'binary_sha256': digest(binary),
        'fixture_manifest_sha256': digest(FIXTURES / 'manifest.json'),
        'cache_state': 'OS-managed cache, source fully hashed immediately before measurement; warm-cache qualification only',
        'concurrent_load': 'One worker instance; no deliberately concurrent benchmark/build. Desktop background load uncontrolled.',
        'clock': 'steady_clock nanoseconds; request entry to first observed Ready/rejection; includes polling delay <= scheduler latency',
        'stages': ['Idle', 'Queued', 'Retirement', 'Open', 'Probe', 'Hash', 'Decode', 'Identity', 'Waveform', 'Verify', 'Publish', 'Ready', 'Cancelled', 'Failed', 'TimedOut'],
        'limits': 'Action <=100 ms, 30-second PCM <=2 seconds, supported boundary sources <=30 seconds. Rejections <=30 seconds, before decode/hash where required.',
        'scope': 'Same PluginSession/worker implementation used by processor; SDK output and decoder comparisons recorded in separate CTest evidence. No audio device or callback deadlines.',
        'runs': [],
    }
    for sequence, (row, deadline) in enumerate(rows):
        source = FIXTURES / row['file']
        before = digest(source)
        if before != row['sha256']:
            raise RuntimeError(f'Changed fixture before import: {row["id"]}')
        result = subprocess.run([str(binary), str(source), row['expected'], str(deadline)], text=True, capture_output=True, timeout=45)
        observation = json.loads(result.stdout)
        after = digest(source)
        observation.update(sequence=sequence, fixture_id=row['id'], source_sha256=before,
                           unchanged=after == before, allocated_disk_bytes=source.stat().st_blocks * 512,
                           exit_code=result.returncode, stderr=result.stderr)
        observation['pass'] = matches(row, observation, deadline) and after == before and result.returncode == 0
        report['runs'].append(observation)
        (output / 'timing.json').write_text(json.dumps(report, indent=2) + '\n')
        print(f'{row["id"]}: {observation["request_to_observed_ready_or_rejection_ns"] / 1e9:.6f}s, '
              f'ack {observation["ack_ns"] / 1e6:.3f}ms, pass={observation["pass"]}', flush=True)
    report['pass'] = all(r['pass'] for r in report['runs'])
    (output / 'timing.json').write_text(json.dumps(report, indent=2) + '\n')
    return 0 if report['pass'] else 1


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, help='New directory for timing.json')
    sys.exit(main(parser.parse_args().output))
