#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
import subprocess
import sys
from types import SimpleNamespace
import wave

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('batch', ROOT / 'scripts/native-import-batch.py')
batch = importlib.util.module_from_spec(spec)
spec.loader.exec_module(batch)


class BatchTests(unittest.TestCase):
    def test_response_measurements_require_exact_complete_ordered_durations(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'events.jsonl'
            header = dict(event='start', schema=1, rows=1, response_measurement_schema=1)
            row = dict(event='row', id='one', request_acknowledgement_nanoseconds=5,
                       request_to_observed_terminal_nanoseconds=2200000000)
            finish = dict(event='finish', status='COMPLETE', completed_rows=1)
            def write(value):
                path.write_text('\n'.join(json.dumps(e) for e in (header, value, finish)))
            write(row)
            self.assertTrue(batch.read_events(path, ['one'])[2])
            for key in ('request_acknowledgement_nanoseconds', 'request_to_observed_terminal_nanoseconds'):
                for value in (None, True, -1, 1.5):
                    write(dict(row, **{key: value}))
                    with self.assertRaises(ValueError): batch.read_events(path, ['one'])
                missing = dict(row); del missing[key]; write(missing)
                with self.assertRaises(ValueError): batch.read_events(path, ['one'])
            write(dict(row, request_acknowledgement_nanoseconds=2200000001))
            with self.assertRaises(ValueError): batch.read_events(path, ['one'])
            for schema in (True, 2, None):
                header['response_measurement_schema'] = schema; write(row)
                with self.assertRaises(ValueError): batch.read_events(path, ['one'])
            del header['response_measurement_schema']; write(row)
            with self.assertRaises(ValueError): batch.read_events(path, ['one'])

    def test_declared_edge_policies_without_search_or_nonfinite_output(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp); oracle = root / 'oracle'; preset = root / 'preset'
            def save(values):
                payload = struct.pack('<' + str(len(values)) + 'f', *values); manifest = b'manifest'
                preset.write_bytes(b'MMUCPRE1' + struct.pack('<IQQ', 1, len(manifest), len(payload)) +
                    hashlib.sha256(manifest).digest() + hashlib.sha256(payload).digest() + manifest + payload)
            fixture = {'channels': 1, 'oracle_frames': 3, 'rate': 48000, 'depth': 32,
                'codec': 'float', 'family': 'WAV', 'mode': 'nonfinite',
                'tolerance': {'lossy_normalized_rms': .001, 'silence_absolute_rms': 1e-6}}
            inspection = {'frames': 3, 'rate': 48000, 'channels': 1, 'storage': 1}
            oracle.write_bytes(struct.pack('<3d', float('nan'), float('inf'), .25)); save([0, 0, .25])
            self.assertEqual(batch.compare_payload(preset, oracle, fixture, inspection)['sanitized_reference_samples'], 2)
            save([float('nan'), 0, .25])
            with self.assertRaises(ValueError): batch.compare_payload(preset, oracle, fixture, inspection)
            fixture.update(family='MP3', codec='mp3', oracle_frames=600, mode='',
                trim={'apple_mp3_decoder_lead_frames': 529})
            inspection['frames'] = 600
            reference = [i / 1024 for i in range(600)]
            oracle.write_bytes(struct.pack('<600d', *reference)); save(reference[529:] + [0] * 529)
            result = batch.compare_payload(preset, oracle, fixture, inspection)
            self.assertEqual(result['fixed_reference_lead_frames'], 529)
            self.assertEqual(result['zero_tail_samples_checked'], 529)
            save(reference[528:-1] + [0] * 529)
            with self.assertRaises(ValueError): batch.compare_payload(preset, oracle, fixture, inspection)
            save(reference[529:] + [0] * 528 + [.01])
            with self.assertRaises(ValueError): batch.compare_payload(preset, oracle, fixture, inspection)

    @unittest.skipUnless(len(sys.argv) == 3, 'requires built payload fixture and state inspector')
    def test_complete_worker_to_independent_verifier_roundtrip(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source = root / 'signal.wav'
            with wave.open(str(source), 'wb') as audio:
                audio.setnchannels(1); audio.setsampwidth(2); audio.setframerate(8000)
                audio.writeframes(struct.pack('<500h', *([8192] * 500)))
            oracle = root / 'signal.f64le'
            oracle.write_bytes(struct.pack('<500d', *([.25] * 500)))
            fixture = {'id': 'owned-mono', 'file': source.name, 'sha256': batch.sha256(source),
                       'oracle_file': oracle.name, 'oracle_sha256': batch.sha256(oracle),
                       'oracle_frames': 500, 'rate': 8000, 'channels': 1, 'depth': 16,
                       'family': 'WAV', 'codec': 'pcm', 'expected': 'accept',
                       'tolerance': {'lossy_normalized_rms': .001, 'silence_absolute_rms': 1e-6}}
            manifest = root / 'manifest.json'
            # More than two accepted imports exercises retirement of both sample slots.
            manifest.write_text(json.dumps({'fixtures': [dict(fixture, id='owned-mono' + str(i)) for i in range(4)]}))
            batch.prepare(SimpleNamespace(manifest=manifest, candidate=Path(sys.argv[1]), inspector=Path(sys.argv[2]),
                output=root / 'batch', select=['*'], max_source_mib=1, max_oracle_mib=1))
            plan = root / 'batch/plan.json'
            # Exercise the historical verifier with real worker output and a synthetic
            # journal. Only the test creates this journal, never the plugin.
            results = plan.parent / 'results'
            results.mkdir()
            (results / 'plan.json').write_bytes(plan.read_bytes())
            rows = json.loads(plan.read_text())['rows']
            events = [dict(event='start', schema=1, rows=len(rows), response_measurement_schema=1,
                           host_path=sys.argv[1], module_path=sys.argv[1])]
            command = [sys.argv[1]]
            for row in rows:
                command.extend([plan.parent / row['source'], results / (row['id'] + '.mmucs')])
            output = subprocess.run(command, check=True, timeout=30, text=True, stdout=subprocess.PIPE)
            observations = [json.loads(line) for line in output.stdout.splitlines()]
            self.assertEqual(len(observations), len(rows))
            for row, observation in zip(rows, observations):
                events.append(dict(event='row', id=row['id'], outcome='ACCEPTED', error_code=0,
                                   preset=row['id'] + '.mmucs', **observation))
            events.append(dict(event='finish', status='COMPLETE', completed_rows=len(rows)))
            (results / 'events.jsonl').write_text('\n'.join(map(json.dumps, events)) + '\n')
            args = SimpleNamespace(plan=plan, manifest=manifest)
            self.assertEqual(batch.verify(args), 0)
            report = json.loads((root / 'batch/results/verification.json').read_text())
            self.assertEqual(report['rows'][0]['maximum_absolute_error'], 0)
            self.assertEqual(report['live_format_acceptance'], 'PENDING')
            self.assertEqual(report['host_identity'], 'REQUIRES_INDEPENDENT_OBSERVATION')
            self.assertNotIn('host_path', report)
            self.assertEqual(len(report['rows']), 4)
            for row in report['rows']:
                measurement = row['response_measurement']
                self.assertFalse(measurement['native_performance_acceptance'])
                self.assertGreaterEqual(measurement['request_to_observed_terminal_nanoseconds'], measurement['request_acknowledgement_nanoseconds'])
            (root / 'batch/sources/owned-mono0.wav').write_bytes(b'changed')
            self.assertEqual(batch.verify(args), 1)

    def test_journal_never_promotes_partial_or_duplicate_rows(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'events.jsonl'
            def write(events):
                path.write_text(''.join(json.dumps(e) + '\n' for e in events))
            start = {'event': 'start', 'schema': 1, 'rows': 2}
            first = {'event': 'row', 'id': 'one'}
            finish = {'event': 'finish', 'status': 'COMPLETE', 'completed_rows': 2}
            write([start, first])
            self.assertFalse(batch.read_events(path, ['one', 'two'])[2])
            write([start, first, first, finish])
            with self.assertRaises(ValueError):
                batch.read_events(path, ['one', 'two'])
            write([start, first, finish])
            with self.assertRaises(ValueError):
                batch.read_events(path, ['one', 'two'])

    def test_front_pair_and_hash_corruption_controls(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            expected = [.25, -.125, .75, .5, -.25, -.5]  # two frames, three channels
            oracle = root / 'oracle.f64le'
            oracle.write_bytes(struct.pack('<6d', *expected))
            fixture = {'channels': 3, 'oracle_frames': 2, 'rate': 8000, 'depth': 16,
                       'codec': 'flac', 'family': 'FLAC', 'tolerance': {'lossy_normalized_rms': .001, 'silence_absolute_rms': 1e-6}}
            inspection = {'frames': 2, 'rate': 8000, 'channels': 2, 'storage': 0}
            preset = root / 'payload.mmucs'
            def save(values):
                payload = struct.pack('<4i', *(int(x * 2147483648) for x in values))
                manifest = b'manifest'
                preset.write_bytes(b'MMUCPRE1' + struct.pack('<IQQ', 1, len(manifest), len(payload)) +
                                   hashlib.sha256(manifest).digest() + hashlib.sha256(payload).digest() + manifest + payload)
            save([.25, .5, -.125, -.25])
            result = batch.compare_payload(preset, oracle, fixture, inspection)
            self.assertEqual(result['maximum_absolute_error'], 0)
            self.assertEqual(result['samples_compared'], 4)
            save([-.125, -.25, .25, .5])
            with self.assertRaises(ValueError):
                batch.compare_payload(preset, oracle, fixture, inspection)
            save([.25, .5, -.125, -.25])
            data = bytearray(preset.read_bytes()); data[-1] ^= 1; preset.write_bytes(data)
            with self.assertRaises(ValueError):
                batch.compare_payload(preset, oracle, fixture, inspection)

    def test_infrastructure_failures_are_not_expected_rejections(self):
        for code in [0, 8, 9, 10, 11, 12]:
            self.assertFalse(batch.rejection_matches('reject', code))
        self.assertTrue(batch.rejection_matches('reject_source_size', 5))
        self.assertFalse(batch.rejection_matches('reject_source_size', 1))
        self.assertTrue(batch.rejection_matches('reject_duration', 6))


if __name__ == '__main__':
    unittest.main(argv=[sys.argv[0]])
