#!/usr/bin/env python3
"""Infrastructure negative controls use tiny owned inputs, never vendored files."""
import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import shutil
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('pins', ROOT / 'scripts/verify-pins.py')
pins = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pins)


class InputVerificationTests(unittest.TestCase):
    def setUp(self):
        self.storage = tempfile.TemporaryDirectory(prefix='marbls-input-verification-')
        self.root = Path(self.storage.name)
        self.addCleanup(self.storage.cleanup)
        self.file = self.root / 'vendor/source.cpp'
        self.file.parent.mkdir()
        self.file.write_bytes(b'pinned source\n')
        self.file.chmod(0o644)
        files = [{'path': 'source.cpp', 'sha256': pins.sha(self.file), 'bytes': 14, 'executable': False}]
        self.manifest = {'components': [{'name': 'fixture', 'root': 'vendor', 'revision': 'a' * 40,
            'tree_sha256': hashlib.sha256(json.dumps(files, sort_keys=True, separators=(',', ':')).encode()).hexdigest(),
            'files': files}]}
        self.cmake = 'set(MARBLS_PIN_FIXTURE "' + 'a' * 40 + '")'

    def verify(self): return pins.verify_sources(self.root, self.manifest, self.cmake)
    def test_matching_inputs(self): self.assertEqual(self.verify(), 1)
    def test_changed_bytes(self):
        self.file.write_bytes(b'changed source')
        with self.assertRaisesRegex(ValueError, 'Hash mismatch'): self.verify()
    def test_wrong_revision(self):
        self.cmake = self.cmake.replace('a' * 40, 'b' * 40)
        with self.assertRaisesRegex(ValueError, 'revision differs'): self.verify()
    def test_missing_file(self):
        self.file.unlink()
        with self.assertRaisesRegex(ValueError, 'Missing input'): self.verify()
    def test_unrecorded_file(self):
        (self.file.parent / 'extra.cpp').write_text('unrecorded')
        with self.assertRaisesRegex(ValueError, 'Unrecorded'): self.verify()
    def test_changed_mode(self):
        self.file.chmod(0o755)
        with self.assertRaisesRegex(ValueError, 'mode differs'): self.verify()
    def test_path_escape(self):
        with self.assertRaisesRegex(ValueError, 'Invalid relative'): pins.local(self.root, '../escape')
    def test_bad_generated_hash(self):
        with self.assertRaisesRegex(ValueError, 'Hash mismatch'): pins.check_file(self.file, '0' * 64)
    def test_bad_generated_size(self):
        with self.assertRaisesRegex(ValueError, 'Size mismatch'): pins.check_file(self.file, pins.sha(self.file), 1)
    def test_missing_recipe_coverage(self):
        directory = self.root / 'tests/fixtures'
        directory.mkdir(parents=True)
        (directory / 'generate.py').write_text("RATES = ()\ndef recipes(): return [{'id': 'required-fixture'}]\n")
        toolchain = directory / 'toolchain.json'
        toolchain.write_text(json.dumps({'version': '9.1',
            'verified_fingerprint': 'FCF986EA15E6E293A5644F10B4322F04D67658D8'}))
        (directory / 'manifest.json').write_text(json.dumps({'toolchain': 'toolchain.json',
            'toolchain_sha256': pins.sha(toolchain), 'fixtures': []}))
        with self.assertRaisesRegex(ValueError, 'Missing required fixture coverage'):
            pins.verify_fixtures(self.root, metadata_only=True)


class SincArtifactTests(unittest.TestCase):
    def test_stale_and_missing_generated_table_are_rejected(self):
        with tempfile.TemporaryDirectory(prefix='marbls-sinc-input-') as directory:
            root = Path(directory)
            for name in ['scripts/generate-sinc-table.py', 'src/dsp/SincTable.h',
                         'docs/dsp-manifest.json', 'tests/render/sinc-contract.json']:
                destination = root/name
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(ROOT/name, destination)
            def check():
                return subprocess.run([sys.executable, str(root/'scripts/generate-sinc-table.py'), '--check'], capture_output=True)
            self.assertEqual(check().returncode, 0)
            table = root/'src/dsp/SincTable.h'
            table.write_text(table.read_text().replace('0x1.0000000000000p+0', '0x0.0p+0', 1))
            self.assertNotEqual(check().returncode, 0)
            table.unlink()
            self.assertNotEqual(check().returncode, 0)


if __name__ == '__main__': unittest.main()
