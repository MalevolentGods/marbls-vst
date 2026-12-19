# SPDX-License-Identifier: AGPL-3.0-only
import importlib.util
from pathlib import Path
import tempfile
import tarfile
import zipfile
import json
from unittest.mock import patch
import unittest

spec = importlib.util.spec_from_file_location("release", Path(__file__).resolve().parents[2]/"scripts/windows-release.py")
release = importlib.util.module_from_spec(spec)
spec.loader.exec_module(release)


class ReleaseTests(unittest.TestCase):
    def test_version(self):
        for tag in ("0.2.0-PRE.1", "0.2.0-PRE.2", "0.2.0-PRE.10", "0.2.0"):
            self.assertEqual(release.parse(tag), ("0.2.0", "-" in tag))
            self.assertEqual(release.names(tag)[0], "MARBLS-Windows-"+tag+".zip")
        for bad in ("v0.2.0", "00.2.0", "0.2", "0.2.0-PRE.0", "0.2.0-PRE.01",
                    "0.2.0-pre.1", "1.2.3-PRE.1-1", "1.2.3\n", "1.2.3+meta"):
            with self.assertRaises(ValueError):
                release.parse(bad)
        with self.assertRaises(ValueError):
            release.validate("999.999.999-PRE.1")

    def test_package(self):
        tag = "0.2.0-PRE.10"
        paths = ["CMakeLists.txt", "tests/Windows.cmake", "scripts/windows-release.py",
                 "tests/qualification/evidence/private.json", "tests/fixtures/generated/private.wav"]

        def command(*args):
            if args[:2] == ("git", "ls-files"):
                return "".join(f"100644 abc 0\t{name}\0" for name in paths)
            if args[:2] == ("git", "status"):
                return ""
            return "fixture"

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            module = root/release.BINARY
            module.parent.mkdir(parents=True)
            module.write_bytes(b"MZ"+bytes(58)+bytes([64, 0, 0, 0])+b"PE\0\0\x64\x86")
            out = root/"dist"
            with patch.object(release, "command", command), patch.object(release, "BUILD", root), \
                    patch.object(release, "validate"):
                release.package(tag, out)
            bundle, source, manifest, sums = [out/name for name in release.names(tag)]
            with zipfile.ZipFile(bundle) as archive:
                self.assertEqual(archive.read(release.BINARY), module.read_bytes())
                self.assertIn("licenses/THIRD_PARTY_NOTICES.md", archive.namelist())
            with tarfile.open(source) as archive:
                self.assertEqual(archive.getnames(), paths[:3])
            self.assertEqual(json.loads(manifest.read_text())["module_sha256"], release.digest(module))
            for line in sums.read_text().splitlines():
                expected, name = line.split("  ")
                self.assertEqual(expected, release.digest(out/name))

    def test_publish(self):
        for tag in ("0.2.0-PRE.1", "0.2.0-PRE.2", "0.2.0-PRE.10", "0.2.0"):
            with tempfile.TemporaryDirectory() as directory:
                out = Path(directory)
                for name in release.names(tag):
                    (out/name).write_text(name)
                releases, events = [], []

                def create(tag, pre, paths):
                    events.append("create")
                    releases.append(dict(tag_name=tag, draft=True, id=42,
                                         assets=[dict(name=p.name, digest="sha256:"+release.digest(p)) for p in paths]))

                def publish(identifier):
                    self.assertEqual(identifier, 42)
                    events.append("publish")
                    releases[0]["draft"] = False

                def run():
                    release.publish(tag, out, lambda: releases, create, publish)

                run()
                run()
                self.assertEqual(events, ["create"] if "-" in tag else ["create", "publish"])
                releases[0]["assets"][0]["digest"] = "sha256:wrong"
                with self.assertRaises(ValueError):
                    run()
                releases[0]["draft"] = True
                releases[0]["assets"] = []
                with self.assertRaises(ValueError):
                    run()
                self.assertTrue(releases[0]["draft"])
                self.assertEqual(events.count("create"), 1)

    def test_failed_upload_stays_draft(self):
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory)
            for name in release.names("1.0.0"):
                (out/name).write_text(name)
            with self.assertRaises(ValueError):
                release.publish("1.0.0", out, lambda: [], lambda *args: None, self.fail)


if __name__ == "__main__":
    unittest.main()
