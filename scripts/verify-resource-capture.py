#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Validate sampled resource reports; never confer native memory acceptance."""
import argparse
import json
from pathlib import Path


def verify_media(report):
    def require(ok, message):
        if not ok: raise ValueError(message)
    def integer(v): return type(v) is int and 0 <= v <= 2**64-1
    require(isinstance(report, dict), 'invalid media journal')
    require(type(report.get('schema')) is int and report['schema'] == 1, 'unsupported media schema')
    for key in ('instance', 'capacity', 'lost', 'held_at_start', 'held_at_stop'):
        require(integer(report.get(key)), 'invalid media '+key)
    require(report['instance'] > 0 and report['capacity'] == 4096, 'invalid journal identity/configuration')
    require(report['lost'] == 0, 'media journal overflow')
    require(report['held_at_start'] == report['held_at_stop'] == 0, 'partial lease capture')
    events = report.get('events')
    require(isinstance(events, list) and len(events) <= report['capacity'], 'invalid media events')
    previous = 0
    admitted = {}
    held = None
    overlaps = []
    for event in events:
        require(isinstance(event, dict), 'invalid media event')
        for key in ('elapsed_ns', 'request', 'kind', 'operation', 'generation_slot', 'generation_epoch'):
            require(integer(event.get(key)), 'invalid event '+key)
        request, kind, op = event['request'], event['kind'], event['operation']
        require(request > 0 and kind <= 2 and op <= 6, 'invalid event identifiers')
        require(event['elapsed_ns'] >= previous, 'media time moved backwards')
        previous = event['elapsed_ns']
        if kind == 0:
            require(request not in admitted, 'duplicate admission')
            admitted[request] = op
            if held and op == 0:
                overlaps.append(dict(save_request=held[0], replacement_request=request))
        else:
            require(op == 4 and admitted.get(request) == 4, 'lease without captured save admission')
            require(event['generation_slot'] < 2 and event['generation_epoch'] > 0, 'invalid lease generation')
            identity = (request, event['generation_slot'], event['generation_epoch'])
            if kind == 1:
                require(held is None, 'nested lease')
                held = identity
            else:
                require(held == identity, 'unmatched lease release')
                held = None
    require(held is None, 'unterminated lease')
    automatic = report.get('automatic_replacement_request', 0)
    require(integer(automatic), 'invalid automatic replacement identity')
    require(not automatic or any(o['replacement_request'] == automatic for o in overlaps), 'automatic replacement lacks captured overlap')
    return dict(instance=report['instance'], events=len(events), automatic_replacement_request=automatic, conservative_admission_overlaps=overlaps,
                native_acceptance=False)


def verify(report):
    def require(ok, message):
        if not ok:
            raise ValueError(message)
    def integer(value):
        return type(value) is int and 0 <= value <= 2**64-1
    require(isinstance(report, dict), 'invalid report')
    require(type(report.get('schema')) is int and report.get('schema') == 1 and report.get('kind') == 'mmucs-resource-capture', 'unsupported report')
    require(report.get('native_acceptance') is False, 'report claims native acceptance')
    for key in ('capacity', 'count', 'lost', 'maximum_gap_ns', 'nominal_interval_ns'):
        require(integer(report.get(key)), 'invalid '+key)
    require(report['capacity'] == 16384 and report['nominal_interval_ns'] == 5000000, 'unexpected capture configuration')
    samples = report.get('samples')
    require(isinstance(samples, list) and 0 < len(samples) == report['count'] <= report['capacity'], 'empty or mismatched samples')
    require(report['lost'] == 0, 'capture overflowed')
    previous = 0
    maximum_gap = 0
    for sample in samples:
        require(isinstance(sample, dict), 'invalid sample')
        for key in ('elapsed_ns', 'accounted_bytes', 'assets', 'request', 'service_elapsed_ns', 'stage', 'operation', 'error', 'hashed_bytes', 'decoded_frames', 'telemetry_sequence', 'voices', 'midi_voices', 'clock_backlog'):
            require(integer(sample.get(key)), 'invalid sample '+key)
        require(type(sample.get('playing')) is bool and type(sample.get('fault')) is bool, 'invalid flags')
        require(sample['elapsed_ns'] >= previous, 'time moved backwards')
        maximum_gap = max(maximum_gap, sample['elapsed_ns']-previous)
        previous = sample['elapsed_ns']
        require(sample['assets'] <= 2 and sample['voices'] <= 24, 'invalid asset/voice counts')
        require(sample['stage'] <= 15 and sample['operation'] <= 6 and sample['error'] <= 255, 'invalid enum')
    require(maximum_gap == report['maximum_gap_ns'], 'gap mismatch')
    media = verify_media(report['media_events']) if 'media_events' in report else None
    return dict(media_events=media, status='PASS_REPORT_CONSISTENCY_ONLY', native_acceptance=False,
                samples=len(samples), maximum_gap_ns=maximum_gap,
                maximum_observed_accounted_bytes=max(s['accounted_bytes'] for s in samples),
                maximum_observed_voices=max(s['voices'] for s in samples))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('report', type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(verify(json.loads(args.report.read_text()))))
    except (ValueError, OSError) as error:
        parser.exit(1, str(error)+'\n')
