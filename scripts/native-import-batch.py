#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Prepare owned fixtures and verify temporary in-plugin import batch evidence.

This tool never installs a plugin, drives a host, or promotes the native matrix.
"""
import argparse
import fnmatch
import hashlib
import json
import math
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
RESPONSE_FIELDS = ('request_acknowledgement_nanoseconds', 'request_to_observed_terminal_nanoseconds')


def require(condition, message):
    if not condition:
        raise ValueError(message)


def sha256(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def owned_path(root, relative):
    path = Path(relative)
    require(not path.is_absolute() and '..' not in path.parts, 'unsafe relative path')
    current = root.resolve()
    for part in path.parts:
        current = current / part
        require(not current.is_symlink(), 'symlink in owned path')
    require(current.resolve().is_relative_to(root.resolve()), 'path escapes batch')
    return current


def read_events(path, ids):
    events = [json.loads(line) for line in Path(path).read_text().splitlines()]
    require(events and events[0].get('event') == 'start', 'missing start event')
    header = events[0]
    require(header.get('schema') == 1 and header.get('rows') == len(ids), 'journal plan mismatch')
    measured = 'response_measurement_schema' in header
    if measured:
        require(type(header['response_measurement_schema']) is int and header['response_measurement_schema'] == 1, 'unsupported response measurements')
    rows = []
    finished = False
    complete = False
    for event in events[1:]:
        require(not finished, 'events after finish')
        if event.get('event') == 'row':
            require(len(rows) < len(ids) and event.get('id') == ids[len(rows)], 'duplicate, unknown or out-of-order row')
            if measured:
                for key in RESPONSE_FIELDS:
                    require(type(event.get(key)) is int and 0 <= event[key] <= 2**63-1, 'missing or invalid response duration: ' + key)
                require(event[RESPONSE_FIELDS[0]] <= event[RESPONSE_FIELDS[1]], 'acknowledgement follows terminal observation')
            else:
                require(not any(key in event for key in RESPONSE_FIELDS), 'response measurements lack schema')
            rows.append(event)
        else:
            require(event.get('event') == 'finish', 'unknown journal event')
            require(event.get('status') in ('COMPLETE', 'ABORTED'), 'unknown finish status')
            require(event.get('completed_rows') == len(rows), 'incorrect completion count')
            complete = event['status'] == 'COMPLETE'
            require(not complete or len(rows) == len(ids), 'incomplete batch claims completion')
            finished = True
    return header, rows, complete


def rejection_matches(expected, code):
    if expected == 'reject_source_size':
        return code == 5
    if expected == 'reject_duration':
        return code == 6
    return expected == 'reject' and code in (1, 2, 3, 4, 5, 6, 7)


def preset_sections(path):
    with Path(path).open('rb') as stream:
        header = stream.read(92)
        require(len(header) == 92 and header[:8] == b'MMUCPRE1', 'bad preset header')
        version, manifest_bytes, payload_bytes = struct.unpack_from('<IQQ', header, 8)
        require(version == 1 and 0 < manifest_bytes <= 1048576, 'unsupported preset manifest')
        require(Path(path).stat().st_size == 92 + manifest_bytes + payload_bytes, 'truncated/trailing preset bytes')
        manifest = stream.read(manifest_bytes)
        require(hashlib.sha256(manifest).digest() == header[28:60], 'manifest hash mismatch')
        digest = hashlib.sha256()
        while chunk := stream.read(65536):
            digest.update(chunk)
        require(digest.digest() == header[60:92], 'payload hash mismatch')
        return manifest, 92 + manifest_bytes, payload_bytes


def compare_payload(preset, oracle, fixture, inspection):
    _, offset, payload_bytes = preset_sections(preset)
    frames = inspection['frames']
    reference_frames = fixture['oracle_frames']
    source_channels = fixture['channels']
    channels = min(source_channels, 2)
    require(source_channels <= 2 or fixture['family'] == 'FLAC', 'unsupported channel selection')
    require(inspection['channels'] == channels and inspection['rate'] == fixture['rate'], 'payload layout/rate mismatch')
    require(frames > 0 and reference_frames > 0 and inspection['storage'] in (0, 1), 'invalid payload shape')
    require(payload_bytes == frames * channels * 4, 'payload size mismatch')
    require(Path(oracle).stat().st_size == reference_frames * source_channels * 8, 'oracle size mismatch')
    require(fixture.get('trim', {}).get('additional_alignment_frames', 0) == 0, 'unsupported alignment policy')
    lead = fixture.get('trim', {}).get('apple_mp3_decoder_lead_frames', 0)
    require(lead == 0 or (lead == 529 and fixture['family'] == 'MP3' and frames == reference_frames and frames > lead), 'invalid fixed MP3 policy')
    lossy = fixture['family'] in ('OGG', 'MP3', 'AAC') or (fixture['family'] == 'M4A' and fixture['codec'] != 'alac')
    require(abs(frames - reference_frames) <= (1 if lossy else 0), 'duration mismatch')
    count = min(frames, reference_frames) - lead
    maximum = 0.0
    sanitized = 0
    tail_samples = 0
    errors = [0.0] * channels
    signals = [0.0] * channels
    with Path(preset).open('rb') as audio, Path(oracle).open('rb') as reference:
        reference.seek(lead * source_channels * 8)
        for start in range(0, count, 4096):
            size = min(4096, count - start)
            values = struct.unpack('<' + str(size * source_channels) + 'd', reference.read(size * source_channels * 8))
            for channel in range(channels):
                audio.seek(offset + (channel * frames + start) * 4)
                actual = struct.unpack('<' + str(size) + ('i' if inspection['storage'] == 0 else 'f'), audio.read(size * 4))
                for index, value in enumerate(actual):
                    value = value / 2147483648 if inspection['storage'] == 0 else value
                    expected = values[index * source_channels + channel]
                    require(math.isfinite(value), 'non-finite decoded sample')
                    if not math.isfinite(expected):
                        require(fixture.get('mode') == 'nonfinite', 'unexpected non-finite oracle')
                        expected = 0.0
                        sanitized += 1
                    error = abs(value - expected)
                    maximum = max(maximum, error)
                    errors[channel] += error * error
                    signals[channel] += expected * expected
        if lead:
            for channel in range(channels):
                audio.seek(offset + (channel * frames + count) * 4)
                tail = struct.unpack('<' + str(lead) + ('i' if inspection['storage'] == 0 else 'f'), audio.read(lead * 4))
                require(all(value == 0 for value in tail), 'untagged MP3 tail is not zero')
                tail_samples += len(tail)
    rms = []
    tolerance = fixture['tolerance']
    for error, signal in zip(errors, signals):
        absolute = math.sqrt(error / count)
        reference_rms = math.sqrt(signal / count)
        normalized = absolute / reference_rms if reference_rms else None
        rms.append({'absolute_error': absolute, 'reference': reference_rms, 'normalized_error': normalized})
        if lossy:
            require(absolute <= tolerance['silence_absolute_rms'] if reference_rms <= tolerance['silence_absolute_rms']
                    else normalized <= tolerance['lossy_normalized_rms'], 'lossy RMS tolerance exceeded')
    if not lossy:
        limit = 1e-6 if inspection['storage'] == 1 else 2.0 ** (1 - int(fixture['depth']))
        require(maximum <= limit, 'lossless sample tolerance exceeded')
    return {'status': 'PASS', 'samples_compared': count * channels, 'maximum_absolute_error': maximum,
            'per_channel_rms': rms, 'duration_error_frames': frames - reference_frames, 'alignment_frames': 0,
            'fixed_reference_lead_frames': lead, 'zero_tail_samples_checked': tail_samples,
            'sanitized_reference_samples': sanitized}


def prepare(args):
    manifest = args.manifest.resolve()
    fixtures = json.loads(manifest.read_text())['fixtures']
    selected = [f for f in fixtures if any(fnmatch.fnmatchcase(f['id'], pattern) for pattern in args.select)]
    require(selected, 'no matching fixtures')
    candidate = args.candidate.resolve(strict=True)
    inspector = args.inspector.resolve(strict=True)
    # Validate inventory before creating the destination; limits are explicit exclusions.
    rows, skipped = [], []
    for fixture in selected:
        require(re.fullmatch(r'[A-Za-z0-9_-]{1,128}', fixture['id']), 'invalid fixture ID')
        source = owned_path(manifest.parent, fixture['file'])
        oracle = owned_path(manifest.parent, fixture['oracle_file']) if fixture.get('oracle_file') else None
        if source.stat().st_size > args.max_source_mib * 1048576 or (oracle and oracle.stat().st_size > args.max_oracle_mib * 1048576):
            skipped.append({'id': fixture['id'], 'status': 'PENDING', 'reason': 'explicit batch size limit'})
            continue
        require(sha256(source) == fixture['sha256'], 'fixture hash mismatch: ' + fixture['id'])
        if oracle:
            require(sha256(oracle) == fixture['oracle_sha256'], 'oracle hash mismatch: ' + fixture['id'])
        require(fixture['expected'] != 'accept' or oracle is not None, 'accepted fixture lacks oracle')
        rows.append((fixture, source, oracle))
    require(rows and len(rows) <= 1024, 'empty or oversized batch')
    args.output.mkdir(parents=True, exist_ok=False)
    (args.output / 'sources').mkdir()
    (args.output / 'oracles').mkdir()
    plan = {'schema': 1, 'kind': 'mmucs-import-batch', 'temporary_before_ga': True,
            'candidate': str(candidate), 'candidate_sha256': sha256(candidate),
            'inspector': str(inspector), 'inspector_sha256': sha256(inspector),
            'fixture_manifest_sha256': sha256(manifest), 'rows': [], 'skipped': skipped}
    for fixture, source, oracle in rows:
        relative = 'sources/' + fixture['id'] + source.suffix
        shutil.copyfile(source, args.output / relative)
        require(sha256(args.output / relative) == fixture['sha256'], 'source changed during copy')
        # The manifest hash binds the complete recipe/decoder metadata. Keep only
        # verification inputs here so the full ordinary matrix fits one UI plan.
        keys = ('id', 'expected', 'sha256', 'oracle_sha256', 'oracle_frames', 'rate',
                'channels', 'depth', 'family', 'codec', 'tolerance', 'mode')
        compact = {key: fixture[key] for key in keys if key in fixture}
        compact['trim'] = {key: fixture.get('trim', {}).get(key, 0) for key in
                           ('additional_alignment_frames', 'apple_mp3_decoder_lead_frames')}
        row = {'id': fixture['id'], 'source': relative, 'fixture': compact}
        if oracle:
            row['oracle'] = 'oracles/' + fixture['id'] + '.f64le'
            shutil.copyfile(oracle, args.output / row['oracle'])
            require(sha256(args.output / row['oracle']) == fixture['oracle_sha256'], 'oracle changed during copy')
        plan['rows'].append(row)
    data = json.dumps(plan, indent=2) + '\n'
    require(len(data.encode()) <= 1048576, 'plan exceeds runner limit; split into smaller batches')
    (args.output / 'plan.json').write_text(data)
    print(json.dumps({'plan': str(args.output.resolve() / 'plan.json'), 'rows': len(rows), 'skipped_pending': len(skipped)}))


def verify(args):
    root = args.plan.resolve().parent
    plan_bytes = args.plan.read_bytes()
    plan = json.loads(plan_bytes)
    require(plan.get('schema') == 1 and plan.get('kind') == 'mmucs-import-batch', 'unsupported plan')
    # Recover complete fixture policy from the manifest already bound by the
    # prepared plan's hash. Never modify a captured plan to tune a comparison.
    require(sha256(args.manifest) == plan['fixture_manifest_sha256'], 'fixture manifest changed')
    fixtures = {f['id']: f for f in json.loads(args.manifest.read_text())['fixtures']}
    results = owned_path(root, 'results')
    require(owned_path(results, 'plan.json').read_bytes() == plan_bytes, 'run plan differs from prepared plan')
    header, events, complete = read_events(owned_path(results, 'events.jsonl'), [r['id'] for r in plan['rows']])
    require(sha256(plan['candidate']) == plan['candidate_sha256'], 'prepared candidate changed')
    require(header.get('module_path') and sha256(header['module_path']) == plan['candidate_sha256'], 'executing module differs from candidate')
    require(sha256(plan['inspector']) == plan['inspector_sha256'], 'state inspector changed')
    require(header.get('host_path'), 'missing host identity')
    report = {'schema': 1, 'status': 'PENDING', 'candidate_sha256': plan['candidate_sha256'],
              # In a macOS plugin JUCE may report the module for
              # currentExecutableFile. Preserve it as a reported path only;
              # identify the host independently by PID and native observation.
              'reported_host_path': header['host_path'],
              'reported_host_path_sha256': sha256(header['host_path']),
              'host_identity': 'REQUIRES_INDEPENDENT_OBSERVATION',
              'events_sha256': sha256(results / 'events.jsonl'), 'plan_sha256': sha256(args.plan),
              'scope': 'Import and saved decoded payload only. Native execution requires independent host observation.',
              'live_format_acceptance': 'PENDING', 'instrument_output': 'PENDING', 'ga': 'PENDING', 'rows': []}
    for row, event in zip(plan['rows'], events):
        result = {'id': row['id'], 'status': 'FAIL'}
        if 'response_measurement_schema' in header:
            result['response_measurement'] = {key: event[key] for key in RESPONSE_FIELDS}
            result['response_measurement']['native_performance_acceptance'] = False
        try:
            fixture = fixtures[row['id']]
            for key, value in row['fixture'].items():
                if key == 'trim':
                    require(all(fixture.get('trim', {}).get(k, 0) == v for k, v in value.items()), 'prepared trim policy mismatch')
                else:
                    require(fixture.get(key) == value, 'prepared fixture mismatch: ' + key)
            source = owned_path(root, row['source'])
            require(sha256(source) == fixture['sha256'], 'owned source changed')
            if event['outcome'] == 'REJECTED':
                require(rejection_matches(fixture['expected'], event['error_code']), 'unexpected rejection')
                require(event.get('retained_previous_sample') is True, 'prior sample not retained')
                result.update(status='PASS', outcome='REJECTED', error_code=event['error_code'])
            else:
                require(event['outcome'] == 'ACCEPTED' and fixture['expected'] == 'accept' and event['error_code'] == 0, 'unexpected acceptance')
                require(event['source_sha256'] == fixture['sha256'], 'imported source hash mismatch')
                require(event['preset'] == row['id'] + '.mmucs', 'unexpected preset path')
                preset = owned_path(results, event['preset'])
                manifest, offset, payload_bytes = preset_sections(preset)
                with tempfile.TemporaryDirectory(prefix='mmucs-inspect-') as temporary:
                    state_file = Path(temporary) / 'state.bin'
                    state_file.write_bytes(manifest)
                    completed = subprocess.run([plan['inspector'], str(state_file)], check=True, capture_output=True, text=True, timeout=30)
                    inspection = json.loads(completed.stdout)
                require(inspection['decode_error'] == 0 and inspection['has_sample'] and inspection['reference_kind'] == 3, 'invalid saved state')
                require(inspection['payload_offset'] == offset and inspection['payload_bytes'] == payload_bytes, 'state payload reference mismatch')
                require(inspection['source_channels'] == fixture['channels'] and inspection['selected_channels'] == [0, 1 if fixture['channels'] > 1 else 0], 'source channel mapping mismatch')
                require(inspection['region_start'] == 0 and inspection['region_end'] == inspection['frames'], 'unexpected import region')
                for key in ('frames', 'rate', 'channels', 'source_channels'):
                    require(event[key] == inspection[key], 'journal/state mismatch: ' + key)
                if fixture['channels'] > 2:
                    require(event['warnings'] & 1, 'missing front-pair warning')
                oracle = owned_path(root, row['oracle'])
                require(sha256(oracle) == fixture['oracle_sha256'], 'oracle hash mismatch')
                result.update(compare_payload(preset, oracle, fixture, inspection))
                if result['sanitized_reference_samples']:
                    require(event['warnings'] & 2, 'missing non-finite sanitization warning')
                result.update(outcome='ACCEPTED', preset_sha256=sha256(preset), inspection=inspection)
            require(sha256(source) == fixture['sha256'], 'owned source changed during verification')
        except (ValueError, KeyError, OSError, subprocess.SubprocessError) as error:
            result['status'] = 'FAIL'
            result['error'] = str(error)
        report['rows'].append(result)
    report['pending_rows'] = [r['id'] for r in plan['rows'][len(events):]]
    report['skipped'] = plan.get('skipped', [])
    report['status'] = 'FAIL' if any(r['status'] == 'FAIL' for r in report['rows']) else ('PASS' if complete else 'PENDING')
    destination = owned_path(results, 'verification.json')
    destination.write_text(json.dumps(report, indent=2, allow_nan=False) + '\n')
    print(json.dumps({'report': str(destination), 'status': report['status'], 'completed_rows': len(events), 'pending_rows': len(report['pending_rows'])}))
    return 1 if report['status'] == 'FAIL' else (2 if report['status'] == 'PENDING' else 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    prepare_parser = commands.add_parser('prepare')
    prepare_parser.add_argument('--manifest', type=Path, default=ROOT / 'tests/fixtures/manifest.json')
    prepare_parser.add_argument('--candidate', type=Path, required=True)
    prepare_parser.add_argument('--inspector', type=Path, required=True)
    prepare_parser.add_argument('--output', type=Path, required=True)
    prepare_parser.add_argument('--select', action='append', required=True, help='fixture ID glob; repeat to combine')
    prepare_parser.add_argument('--max-source-mib', type=int, default=100)
    prepare_parser.add_argument('--max-oracle-mib', type=int, default=128)
    verify_parser = commands.add_parser('verify')
    verify_parser.add_argument('plan', type=Path)
    verify_parser.add_argument('--manifest', type=Path, default=ROOT / 'tests/fixtures/manifest.json')
    args = parser.parse_args()
    try:
        return prepare(args) if args.command == 'prepare' else verify(args)
    except (ValueError, KeyError, OSError, json.JSONDecodeError) as error:
        parser.exit(1, str(error) + '\n')


if __name__ == '__main__':
    raise SystemExit(main())
