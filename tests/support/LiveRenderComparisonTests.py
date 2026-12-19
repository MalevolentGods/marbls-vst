# SPDX-License-Identifier: AGPL-3.0-only
"""Small synthetic Live export controls for both platforms."""
import contextlib
import importlib.util
import io
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

script = Path(__file__).resolve().parents[2] / "scripts/compare-live-renders.py"
spec = importlib.util.spec_from_file_location("compare", script)
compare = importlib.util.module_from_spec(spec)
spec.loader.exec_module(compare)


def chunk(name, payload):
    return struct.pack("<4sI", name, len(payload)) + payload + bytes(len(payload) % 2)


def wave(samples, code=3, rate=48000):
    fmt = struct.pack("<HHIIHH", code, 2, rate, rate * 8, 8, 32)
    if code == 65534:
        fmt += struct.pack("<HHI", 22, 32, 3) + compare.FLOAT_GUID
    pcm = struct.pack(f"<{len(samples)}f", *samples)
    return chunk(b"RIFF", b"WAVE" + chunk(b"JUNK", b"odd") + chunk(b"fmt ", fmt)
                 + chunk(b"data", pcm))


class LiveRenderTests(unittest.TestCase):
    def test_comparison(self):
        original = [0.25, -0.5, 0, 0]
        with tempfile.TemporaryDirectory() as directory, patch.object(compare, "FRAMES", 2):
            ref = Path(directory) / "reference.wav"
            actual = Path(directory) / "actual.wav"
            ref.write_bytes(wave(original))
            with patch.object(sys, "argv", [str(script), str(ref), str(actual)]), \
                    contextlib.redirect_stdout(io.StringIO()):
                for samples, status in [(original, 0), ([0.25, -0.5, 0, 0.000009], 0),
                                        ([0.25, -0.5, 0, 0.000011], 1),
                                        ([0, 0, 0.25, -0.5], 1), ([-0.5, 0.25, 0, 0], 1),
                                        ([0.5, -1, 0, 0], 1)]:
                    actual.write_bytes(wave(samples, code=65534))
                    self.assertEqual(compare.main(), status)
            for invalid in (wave(original, code=1), wave(original, rate=44100),
                            wave(original)[:-1], wave(original[:2]), wave([0] * 4),
                            wave([1, 0, float("nan"), 0]), wave([1, float("inf"), 0, 0])):
                actual.write_bytes(invalid)
                with self.assertRaises(ValueError):
                    compare.read_render(actual)


if __name__ == "__main__":
    unittest.main()
