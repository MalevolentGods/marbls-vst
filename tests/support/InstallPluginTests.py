# SPDX-License-Identifier: AGPL-3.0-only
"""Exercise the real signed bundle in an isolated VST3 folder."""
from pathlib import Path
import runpy
import sys
import tempfile
import unittest
from unittest.mock import patch

install = runpy.run_path(str(Path(__file__).resolve().parents[2] / 'scripts/install-plugin.py'))['install']
SOURCE = Path(sys.argv.pop(1))


class InstallPluginTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.directory = Path(folder.name).resolve()
        self.target = self.directory / 'MARBLS.vst3'

    def test_legacy_bundle_needs_backup_outside_scan_path(self):
        legacy = self.directory / 'MalevolentMucs.vst3'
        legacy.mkdir()
        with self.assertRaisesRegex(ValueError, 'MalevolentMucs'):
            install(SOURCE, self.directory)
        self.assertEqual(list(self.directory.iterdir()), [legacy])

    def test_fresh_and_repeat(self):
        install(SOURCE, self.directory)
        stale = self.target / 'stale'
        stale.touch()
        install(SOURCE, self.directory)
        self.assertFalse(stale.exists())
        binary = 'Contents/MacOS/MARBLS'
        self.assertEqual((self.target / binary).read_bytes(), (SOURCE / binary).read_bytes())

    def test_failed_replacement_restores_previous_bundle(self):
        self.target.mkdir()
        marker = self.target / 'original'
        marker.touch()
        rename = Path.rename

        def fail_publication(path, destination):
            if path.name == self.target.name and destination == self.target:
                raise OSError('publication failed')
            return rename(path, destination)

        with patch.object(Path, 'rename', fail_publication), self.assertRaisesRegex(OSError, 'publication failed'):
            install(SOURCE, self.directory)
        self.assertTrue(marker.exists())
        self.assertEqual(list(self.directory.iterdir()), [self.target])


if __name__ == '__main__':
    unittest.main()
