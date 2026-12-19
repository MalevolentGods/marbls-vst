#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Compare MARBLS 16-bar Live exports without gain or time alignment."""
import argparse
import math
from pathlib import Path
import struct
import sys
from array import array

FRAMES = 1_536_000
LIMIT = 1e-5
FLOAT_GUID = bytes.fromhex("03000000 0000 1000 8000 00aa00389b71")


def read_render(path):
    data = path.read_bytes()
    if (data[:4] != b"RIFF" or data[8:12] != b"WAVE"
            or int.from_bytes(data[4:8], "little") != len(data) - 8):
        raise ValueError(f"{path}: invalid RIFF/WAVE size or signature")
    chunks = {}
    pos = 12
    while pos < len(data):
        tag, size = struct.unpack_from("<4sI", data, pos)
        pos += 8
        end = pos + size
        if tag in (b"fmt ", b"data"):
            if tag in chunks:
                raise ValueError(f"{path}: duplicate {tag!r}")
            chunks[tag] = data[pos:end]
        pos = end + size % 2
    if pos != len(data) or len(chunks.get(b"data", b"")) != FRAMES * 8:
        raise ValueError(f"{path}: expected {FRAMES} complete stereo frames")
    fmt = chunks.get(b"fmt ", b"")
    code, channels, rate, byte_rate, stride, bits = struct.unpack_from("<HHIIHH", fmt)
    extended = (code == 65534 and fmt[16:20] == b"\x16\0\x20\0"
                and fmt[24:40] == FLOAT_GUID)
    if (not (code == 3 or extended)
            or (channels, rate, byte_rate, stride, bits) != (2, 48000, 384000, 8, 32)):
        raise ValueError(f"{path}: expected stereo 48 kHz IEEE float32")
    samples = array("f", chunks[b"data"])
    if sys.byteorder == "big":
        samples.byteswap()
    if not all(map(math.isfinite, samples)) or not any(samples):
        raise ValueError(f"{path}: non-finite or silent render")
    return samples


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("candidate", type=Path)
    args = parser.parse_args()
    try:
        reference = read_render(args.reference)
        candidate = read_render(args.candidate)
    except (OSError, ValueError, struct.error) as exc:
        parser.error(str(exc))
    peak, index = max((abs(a - b), i) for i, (a, b) in enumerate(zip(reference, candidate)))
    print(f"{args.candidate}: peak error {peak:.10g} (limit {LIMIT:g})")
    if peak > LIMIT:
        print(f"FAIL at zero-based frame {index // 2}, channel {'LR'[index % 2]}")
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
