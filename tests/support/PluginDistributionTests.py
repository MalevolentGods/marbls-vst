#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Guard the shipped module as well as the source against diagnostic leftovers."""
from pathlib import Path
import plistlib
import re
import sys
import unittest

ROOT = Path(__file__).resolve().parents[2]
MODULE = Path(sys.argv[1])


class PluginDistributionTests(unittest.TestCase):
    def test_finder_package_marker(self):
        contents = MODULE.parents[1]
        info = plistlib.loads((contents / "Info.plist").read_bytes())
        self.assertEqual(info["CFBundlePackageType"], "BNDL")
        marker = contents / "PkgInfo"
        self.assertTrue(marker.is_file() and not marker.is_symlink())
        self.assertEqual(marker.read_bytes(), b"BNDL????")

    def test_product_identity(self):
        info = plistlib.loads((MODULE.parents[1] / "Info.plist").read_bytes())
        self.assertEqual(MODULE.parents[2].name, "MARBLS.vst3")
        self.assertEqual(MODULE.name, "MARBLS")
        for key in ("CFBundleExecutable", "CFBundleName", "CFBundleDisplayName"):
            self.assertEqual(info[key], "MARBLS")
        self.assertEqual(info["CFBundleIdentifier"], "com.malevolentgods.marbls")

    def test_instrument_editor_and_preset_filters(self):
        binary = MODULE.read_bytes()
        for label in (b"MARBLS sample instrument", b"MARBLS Controller",
                      b"*.marbls;*.mmucs", b"*.marbls\0"):
            with self.subTest(label=label):
                self.assertTrue(label in binary)
        self.assertFalse(b"Malevolent Mucs" in binary)

    def test_musician_menu_in_compiled_module(self):
        binary = MODULE.read_bytes()
        for label in (b"Replace recording...", b"Relink matching sample...",
                      b"Collect Sample Into Project...", b"Select Project Folder...",
                      b"Save portable preset...", b"Load portable preset..."):
            with self.subTest(label=label):
                self.assertTrue(label in binary)

    def test_no_qualification_commands_in_compiled_module(self):
        binary = MODULE.read_bytes()
        for marker in (b"Run import qualification batch", b"Copy timing report",
                       b"Start resource capture", b"Stop and copy resource capture",
                       b"Arm replacement during next save", b"mmucs-import-batch",
                       b"mmucs-resource-capture", b"automatic_replacement_request"):
            with self.subTest(marker=marker):
                self.assertFalse(marker in binary)

    def test_no_runner_or_capture_hooks_in_product_sources(self):
        paths = [ROOT / "CMakeLists.txt", *(ROOT / "src").rglob("*")]
        for path in paths:
            if path.is_file() and path.suffix in (".txt", ".cpp", ".h", ".mm"):
                with self.subTest(path=path.relative_to(ROOT)):
                    leftover = self.forbidden.search(path.read_text())
                    self.assertIsNone(leftover)

    forbidden = re.compile(r"[Ii]mportBatch|[Rr]esourceCapture|MediaCaptureReport|"
                           r"LeaseReplacement|leaseEvent|timingReportJson|sampleResources")


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
