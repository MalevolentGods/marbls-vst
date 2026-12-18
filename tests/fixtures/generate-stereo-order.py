#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
"""Generate a quiet, asymmetric stereo marker for native channel-order listening."""
from array import array
import hashlib
import json
import math
from pathlib import Path
import sys
import wave

ROOT = Path(__file__).resolve().parents[2]
DESTINATION = ROOT / 'tests/fixtures/generated/listening-stereo-order.wav'
RATE = 48000


def main():
    samples = array('h')
    for frame in range(4 * RATE):
        second, offset = divmod(frame, RATE)
        time = offset / RATE
        envelope = min(1.0, time / 0.01, (1.0 - time) / 0.01)
        left = 0.125 * envelope * math.sin(2 * math.pi * 330 * time) if second == 0 else 0
        right = 0.125 * envelope * math.sin(2 * math.pi * 660 * time) if second == 2 else 0
        samples.extend((round(32767 * left), round(32767 * right)))
    if sys.byteorder != 'little':
        samples.byteswap()
    DESTINATION.parent.mkdir(parents=True, exist_ok=True)
    with DESTINATION.open('xb') as stream:
        with wave.open(stream, 'wb') as output:
            output.setnchannels(2)
            output.setsampwidth(2)
            output.setframerate(RATE)
            output.writeframes(samples.tobytes())
    with wave.open(str(DESTINATION), 'rb') as check:
        assert (check.getnchannels(), check.getsampwidth(), check.getframerate(), check.getnframes()) == (2, 2, RATE, 4 * RATE)
        decoded = array('h', check.readframes(4 * RATE))
    if sys.byteorder != 'little':
        decoded.byteswap()
    for second in range(4):
        block = decoded[second * RATE * 2:(second + 1) * RATE * 2]
        assert (any(block[0::2]), any(block[1::2])) == ((second == 0), (second == 2))
    identity = {
        'file': str(DESTINATION.relative_to(ROOT)),
        'sha256': hashlib.sha256(DESTINATION.read_bytes()).hexdigest(),
        'recipe_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        'rate_hz': RATE, 'channels': 2, 'bits': 16, 'frames': 4 * RATE,
        'duration_seconds': 4,
        'sequence': ['0-1 s: 330 Hz left only', '1-2 s: silence', '2-3 s: 660 Hz right only', '3-4 s: silence'],
        'peak_dbfs_approximate': -18.06,
        'rights': 'Generated mathematical tones; CC0-1.0.',
        'verification': 'Reopened PCM metadata and per-second channel activity assertions passed.',
        'scope': 'Synthetic stereo-order and repitch/reverse boundary listening; does not replace musical fixture trials.'
    }
    DESTINATION.with_suffix('.json').write_text(json.dumps(identity, indent=2) + '\n')
    print(json.dumps(identity, indent=2))


if __name__ == '__main__':
    main()
