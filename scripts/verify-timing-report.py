#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Check a flattened PluginSession TimingReport; never grants native acceptance."""
import argparse
import json
from pathlib import Path


def verify(report, second=None):
    if not isinstance(report, dict):
        raise ValueError('report must be an object')
    def integer(key):
        value = report.get(key)
        if type(value) is not int or not 0 <= value < 2**64:
            raise ValueError(f'{key}: expected unsigned 64-bit integer')
        return value
    counts = [integer(key) for key in ('begun', 'completed', 'observed')]
    if not counts[0] or len(set(counts)) != 1:
        raise ValueError('nonempty begun/completed/observed counts must match')
    for key in ('lost', 'invalid', 'missedDeadlines'):
        if integer(key):
            raise ValueError(f'{key} must be zero')
    for key in ('numerator', 'denominator'):
        if not 0 < integer(key) < 2**32:
            raise ValueError(f'{key}: expected positive 32-bit timebase')
    for key in ('samplesComplete', 'deadlinePassed'):
        if report.get(key) is not True:
            raise ValueError(f'{key} must be true')
    maximum = integer('maximum')
    histogram = report.get('histogram')
    if (not isinstance(histogram, list) or len(histogram) != 65
            or any(type(n) is not int or not 0 <= n < 2**64 for n in histogram)):
        raise ValueError('histogram must contain 65 unsigned 64-bit counts')
    if sum(histogram) != counts[0]:
        raise ValueError('histogram count differs from observed count')
    highest = max(i for i, count in enumerate(histogram) if count)
    if highest != maximum.bit_length():
        raise ValueError('histogram and maximum disagree')
    result = {'status': 'PASS_REPORT_CONSISTENCY_ONLY', 'observed': counts[0],
              'native_acceptance': False}
    if second is not None:
        verify(second)
        fields = ('begun', 'completed', 'observed', 'lost', 'invalid',
                  'missedDeadlines', 'numerator', 'denominator',
                  'samplesComplete', 'deadlinePassed', 'maximum', 'histogram')
        changed = [key for key in fields if report[key] != second[key]]
        if changed:
            raise ValueError('snapshots are not stable: ' + ', '.join(changed))
        result['stable_pair'] = True
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('report', type=Path)
    parser.add_argument('--stable-with', type=Path,
                        help='require matching valid timing fields in a second snapshot; '
                             'does not prove host quiescence or instance identity')
    args = parser.parse_args()
    try:
        second = None
        if args.stable_with:
            second = json.loads(args.stable_with.read_text())
            if not isinstance(second, dict):
                raise ValueError('second report must be an object')
        result = verify(json.loads(args.report.read_text()), second)
    except (OSError, ValueError) as error:
        parser.exit(1, f'FAIL: {error}\n')
    print(json.dumps(result))


if __name__ == '__main__':
    main()
