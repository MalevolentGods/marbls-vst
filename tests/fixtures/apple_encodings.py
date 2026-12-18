#!/usr/bin/env python3
"""Encode 20/32-bit ALAC with Apple; decode only with independent native FFmpeg.

Requires macOS codec service access (sandboxed afconvert may expose no ALAC).
Uses only deterministic generated files, never the user's source audio.
"""
import json
import struct
from generate import Generator, HERE, OUTPUT, RATES, signal, wav, write_owned


def main():
    g = Generator()
    rows = []
    for rate in RATES:
        for channels in (1, 2):
            for depth, flags in ((20, 2), (32, 4)):
                values = signal(max(32, rate // 16), channels, depth)
                aligned = [x << (32 - depth) for x in values]
                source = OUTPUT / 'apple-encoder-input.wav'
                write_owned(source, wav(rate, channels, 32, aligned))
                encoded = OUTPUT / 'apple-encoder-output.m4a'
                g.run(['/usr/bin/afconvert', '-f', 'm4af', '-d', f'alac/{flags}', source, encoded])
                path = OUTPUT / f'M4A-alac-{rate}-{channels}ch-{depth}bit.m4a'
                # Remove the wall-clock metadata produced by Apple's encoder.
                g.run([g.ffmpeg, '-hide_banner', '-loglevel', 'error', '-nostdin', '-y',
                       '-i', encoded, '-c:a', 'copy', '-map_metadata', '-1', '-fflags', '+bitexact', path])
                row = dict(id=path.stem, family='M4A', codec='alac', rate=rate,
                           channels=channels, depth=depth, frames=len(values)//channels,
                           expected='accept', encoder='Apple afconvert; target macOS 26.6.2 build 25G83')
                record = g.observe(row, path)
                assert int(record['trim']['stream']['bits_per_raw_sample']) == depth
                raw = (HERE / record['oracle_file']).read_bytes()
                assert len(raw) == len(values) * 8
                actual = struct.unpack('<' + 'd' * len(values), raw)
                expected = [x / (2 ** (depth - 1)) for x in values]
                assert actual == tuple(expected), f'Integer precision lost: {row["id"]}'
                rows.append(record)
    (OUTPUT / 'apple-observed.json').write_text(json.dumps(rows, indent=2) + '\n')
    (OUTPUT / 'apple-commands.json').write_text(json.dumps(g.commands, indent=2) + '\n')
    print(f'PASS {len(rows)} 20/32-bit ALAC encodings independently decoded with exact low-bit preservation.')


if __name__ == '__main__':
    main()
