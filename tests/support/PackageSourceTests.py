# SPDX-License-Identifier: AGPL-3.0-only
"""Regression checks for the local source staging boundary."""
from pathlib import Path
import json
import runpy
import unittest
import tempfile
import os
from unittest.mock import patch

package = runpy.run_path(str(Path(__file__).resolve().parents[2] / 'scripts/package-source.py'))
include = package['include']


class PackageSourceTests(unittest.TestCase):
    def test_synthetic_receipt(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            receipt = root / 'T097'
            (receipt / 'paused-retest-20261215').mkdir(parents=True)
            inventory = receipt / 'paused-retest-20261215/sources.json'
            inputs = {'src/example.cpp': 'abc', 'CMakeLists.txt': 'def'}
            inventory.write_text(json.dumps(inputs))
            (receipt / 'environment.json').write_text(json.dumps({
                'candidate_sha256': 'candidate',
                'source_inventory_sha256': package['digest'](inventory)}))
            validate = package['validate_candidate']
            with patch.dict(validate.__globals__, RECEIPT=receipt):
                self.assertEqual(validate(inputs, 'candidate')['listening_inputs_sha256'],
                                 package['digest'](inventory))
                for changed in ({}, {**inputs, 'src/new.cpp': 'extra'},
                                {**inputs, 'CMakeLists.txt': 'different'}):
                    with self.assertRaises(ValueError):
                        validate(changed, 'candidate')
                with self.assertRaises(ValueError):
                    validate(inputs, 'other')
                inventory.write_text('{}')
                with self.assertRaisesRegex(ValueError, 'inventory mismatch'):
                    validate(inputs, 'candidate')
                inventory.unlink()
                with self.assertRaises(FileNotFoundError):
                    validate(inputs, 'candidate')
                for mode in ('optimized', 'tempo', 'prepared', 'marbls', 'presets'):
                    with self.assertRaises(FileNotFoundError):
                        validate(inputs, 'candidate', **{mode: True})


    def test_private_material(self):
        for name in ('docs/screenshots/private.png', 'tests/fixtures/generated/manifest.json', 'tests/fixtures/song.wav', 'tests/fixtures/private.inc',
                     'tests/fixtures/listening-material.json', 'tests/fixtures/musical-material.json',
                     'tests/qualification/evidence/native/test.py', 'build/sample.cpp',
                     'tests/reference/generated/test.inc', '.env', 'tests/fixtures/generated/test.py'):
            self.assertFalse(include(Path(name)), name)

    def test_build_material(self):
        for name in ('docs/screenshots/explore.png', 'docs/screenshots/details.png',
                     'LICENSE', 'Makefile', 'src/plugin/Vst3Processor.cpp',
                     'cmake/PluginInfo.plist.in', 'third_party/JUCE/LICENSE.md',
                     'licenses/cobbles/LICENSE', 'tests/fixtures/manifest.json',
                     'tests/fixtures/LiveTempo.inc', 'tests/fixtures/patches/fix.patch', 'tests/qualification/RenderBatchState.cpp'):
            self.assertTrue(include(Path(name)), name)


@unittest.skipUnless(os.environ.get('MARBLS_EVIDENCE'), 'external receipt audit')
class HistoricalReceiptTests(unittest.TestCase):
    def test_presets_receipt(self):
        receipt = package['RECEIPT'].parent / 'T101/inputs.json'
        data = json.loads(receipt.read_bytes())
        metadata = package['validate_candidate'](data['inputs'], data['candidate_sha256'], presets=True)
        self.assertEqual(metadata['preset_bank_sha256'], package['digest'](receipt))

    def test_marbls_receipt(self):
        receipt = package['RECEIPT'].parent / 'T100/editor-fit/inputs.json'
        record = json.loads(receipt.read_bytes())
        validate = package['validate_candidate']
        inputs, binary = record['inputs'], record['candidate_sha256']
        self.assertEqual(validate(inputs, binary, marbls=True)['marbls_sha256'], package['digest'](receipt))
        with self.assertRaises(ValueError):
            validate(inputs, 'wrong', marbls=True)
        for name in ('src/plugin/PluginIds.h', 'cmake/PluginInfo.plist.in', 'scripts/install-plugin.py'):
            with self.subTest(name=name), self.assertRaises(ValueError):
                validate({**inputs, name: 'wrong'}, binary, marbls=True)

    def test_prepared_receipt(self):
        receipt = package['RECEIPT'].parent / 'T100/recheck-e76c6eea/inputs.json'
        inputs = json.loads(receipt.read_bytes())['inputs']
        candidate = 'e76c6eea5e46b655d8d16b80768bba8bda3e37a99de484d547b843ba37c28706'
        validate = package['validate_candidate']
        with self.assertRaises(ValueError):
            validate(inputs, candidate, tempo=True)
        metadata = validate(inputs, candidate, prepared=True)
        self.assertEqual(metadata, {'prepared_sha256': package['digest'](receipt),
                                    'listening': 'PENDING', 'native': 'PENDING'})
        for name in ('src/plugin/Vst3Processor.cpp', 'src/dsp/SincReader.cpp',
                     'src/state/SnapshotBroker.h', 'tests/integration/Vst3PreparationTests.cpp',
                     'tests/fixtures/LiveTempo.inc', 'tests/CMakeLists.txt'):
            with self.subTest(name=name), self.assertRaises(ValueError):
                validate({**inputs, name: 'wrong'}, candidate, prepared=True)
        for files in ({**inputs, 'src/unlisted.h': candidate},
                      {k: v for k, v in inputs.items() if k != 'src/plugin/Parameters.cpp'}):
            with self.assertRaises(ValueError):
                validate(files, candidate, prepared=True)
        with self.assertRaises(ValueError):
            validate(inputs, 'wrong', prepared=True)

    def test_optimized_receipt(self):
        receipt = package['RECEIPT'].parent / 'T100/recheck-20261215/environment.json'
        inputs = json.loads(receipt.read_bytes())['inputs']
        candidate = '0c80cff372df5e61f0f3f0afa4ef1baae25ea85fbb6f159e05eda4b93aee8d97'
        listening = '500143eea3974cd7916982f596c2b29d50219d5aecf6075933af10744c5ddb40'
        validate = package['validate_candidate']
        metadata = validate(inputs, candidate, optimized=True)
        self.assertEqual(metadata['listening'], 'PENDING')
        self.assertNotIn('listening_inputs_sha256', metadata)
        self.assertEqual(metadata['recheck_sha256'], package['digest'](receipt))
        with self.assertRaises(ValueError):
            validate(inputs, candidate)
        with self.assertRaises(ValueError):
            validate(inputs, listening, optimized=True)
        for changed in ({**inputs, 'src/new.cpp': candidate},
                        {**inputs, 'src/dsp/SincReader.cpp': listening},
                        {k: v for k, v in inputs.items() if k != 'CMakeLists.txt'}):
            with self.assertRaises(ValueError):
                validate(changed, candidate, optimized=True)
        old = json.loads((package['RECEIPT'] / 'paused-retest-20261215/sources.json').read_bytes())
        self.assertIn('listening_inputs_sha256', validate(old, listening))
        with self.assertRaises(ValueError):
            validate(old, candidate)

    def test_tempo_receipt(self):
        t100 = package['RECEIPT'].parent / 'T100'
        receipt = t100 / 'tempo-continuity/environment.json'
        files = json.loads((t100 / 'recheck-20261215/environment.json').read_bytes())['inputs']
        updated = json.loads(receipt.read_bytes())['sha256']
        candidate = updated['build/release/MalevolentMucs.vst3/Contents/MacOS/MalevolentMucs']
        changed = ('src/plugin/Vst3Processor.cpp', 'tests/fixtures/LiveTempo.inc',
                   'tests/integration/BeatTriggerTests.cpp')
        files.update({name: updated[name] for name in changed})
        validate = package['validate_candidate']
        self.assertEqual(validate(files, candidate, tempo=True)['tempo_sha256'], package['digest'](receipt))
        for name in (*changed, 'src/dsp/SincReader.cpp'):
            with self.assertRaises(ValueError):
                validate({**files, name: 'wrong'}, candidate, tempo=True)
        with self.assertRaises(ValueError):
            validate(files, 'wrong', tempo=True)
        with self.assertRaises(ValueError):
            validate(files, candidate, optimized=True)

if __name__ == '__main__':
    unittest.main()
