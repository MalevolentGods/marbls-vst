# SPDX-License-Identifier: AGPL-3.0-only
"""Check the qualification driver without opening any recordings."""
import contextlib
import importlib.util
import io
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

script = Path(__file__).resolve().parents[1] / 'qualification/run-import-timing.py'
spec = importlib.util.spec_from_file_location('import_timing', script)
driver = importlib.util.module_from_spec(spec)
spec.loader.exec_module(driver)


class ImportTimingTests(unittest.TestCase):
    def setUp(self):
        folder = TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        root = Path(folder.name)
        self.out = root / 'output'
        self.manifest = root / 'manifest.json'
        self.rows = json.loads((driver.FIXTURES / 'manifest.json').read_text())['fixtures']
        self.rows = [r for r in self.rows if r.get('sparse') or r['id'] == 'owned-reflections-30s']
        self.normal = next(r for r in self.rows if not r.get('sparse'))
        self.changes = {}
        self.change_target = self.normal

    def run_driver(self):
        self.manifest.write_text(json.dumps({'fixtures': self.rows}))

        def digest(path):
            return next((r['sha256'] for r in self.rows if path == self.manifest.parent / r['file']), 'unused')

        def simulate(args, **kwargs):
            row = next(r for r in self.rows if str(self.manifest.parent / r['file']) == args[1])
            ready = row['expected'] == 'accept'
            result = {'pass': True, 'ack_ns': 100_000_000, 'source': args[1],
                      'expected': row['expected'], 'deadline_seconds': int(args[3]),
                      'error': {'accept': 0, 'reject_source_size': 5, 'reject_duration': 6}[row['expected']],
                      'request_to_observed_ready_or_rejection_ns': int(args[3]) * 10**9,
                      'decoded_frames': row['oracle_frames'] if ready else 0,
                      'source_bytes': row['bytes'], 'maximum_read_bytes': 65536,
                      'hashed_bytes': 2 * row['bytes'] if ready else 0,
                      'stage': 11 if ready else 13}
            if row is self.change_target:
                result.update(self.changes)
            return subprocess.CompletedProcess(args, 0, json.dumps(result), '')

        for row in self.rows:
            source = self.manifest.parent / row['file']
            source.parent.mkdir(exist_ok=True)
            source.touch()
        with (patch.object(driver, 'FIXTURES', self.manifest.parent),
              patch.object(driver, 'digest', digest),
              patch.object(driver.subprocess, 'run', simulate),
              patch.object(driver.platform, 'platform', return_value='test'),
              contextlib.redirect_stdout(io.StringIO())):
            return driver.main(self.out)

    def test_exact_limits_and_workloads(self):
        self.assertEqual(self.run_driver(), 0)
        runs = json.loads((self.out / 'timing.json').read_text())['runs']
        self.assertEqual([r['fixture_id'] for r in runs], [self.normal['id']] * 3 +
                         [r['id'] for r in self.rows if r.get('sparse')])

    def test_short_substitute(self):
        self.normal['oracle_frames'] = 3000
        with self.assertRaises(ValueError):
            self.run_driver()

    def test_missing_boundary(self):
        self.rows.remove(next(r for r in self.rows if r.get('sparse')))
        with self.assertRaises(ValueError):
            self.run_driver()

    def test_existing_evidence(self):
        self.out.mkdir()
        report = self.out / 'timing.json'
        report.write_text('retained')
        with self.assertRaises(FileExistsError):
            self.run_driver()
        self.assertEqual(report.read_text(), 'retained')

    def test_wrong_frame_count(self):
        self.changes['decoded_frames'] = 3000
        self.assertEqual(self.run_driver(), 1)

    def test_deadline(self):
        self.changes['request_to_observed_ready_or_rejection_ns'] = 2_000_000_001
        self.assertEqual(self.run_driver(), 1)

    def test_wrong_rejection(self):
        self.change_target = next(r for r in self.rows if r['expected'] == 'reject_duration')
        self.changes['error'] = 5
        self.assertEqual(self.run_driver(), 1)

    def test_mislabeled_result(self):
        self.changes['source'] = 'other.wav'
        self.assertEqual(self.run_driver(), 1)

    def test_incomplete_hash(self):
        self.changes['hashed_bytes'] = self.normal['bytes']
        self.assertEqual(self.run_driver(), 1)

    def test_read_limit(self):
        self.changes['maximum_read_bytes'] = 65537
        self.assertEqual(self.run_driver(), 1)

    def test_size_boundary_substitution(self):
        next(r for r in self.rows if r['id']=='boundary-2147483648-video')['bytes'] -= 1
        with self.assertRaises(ValueError):
            self.run_driver()


if __name__ == '__main__':
    unittest.main()
