#!/usr/bin/env python3
"""Re-decode existing fixtures and check source values and decoder regressions."""
import json
import struct
import subprocess
from generate import Generator, HERE, OUTPUT, digest, signal, write_owned


def main():
    g = Generator()
    rows = []
    for name in ('observed.json', 'edge-observed.json', 'apple-observed.json'):
        rows += json.loads((OUTPUT / name).read_text())
    exact = decoded = 0
    for row in rows:
        if 'oracle_sha256' not in row: continue
        source = HERE / row['file']
        assert digest(source) == row['sha256'], row['id']
        output = OUTPUT / 'oracle-regression.f64le'
        g.run([g.ffmpeg, '-hide_banner', '-loglevel', 'error', '-nostdin', '-y',
               *row.get('oracle_input_format', []), '-i', source, '-map', '0:a:0', '-vn',
               '-c:a', 'pcm_f64le', '-f', 'f64le', output])
        if 'vorbis_fixed_granule' in row.get('trim', {}):
            from vorbis_oracle import decode
            trimming = decode(g, source, output, row['channels'])
            expected_trim = row['trim']['vorbis_fixed_granule']
            assert trimming['raw_sha256'] == expected_trim['raw_sha256'], row['id']
            assert trimming['links'] == expected_trim['links'], row['id']
        assert digest(output) == row['oracle_sha256'], row['id']
        decoded += 1
        if row.get('sparse') or 'frames' not in row or row.get('mode') == 'nonfinite': continue
        if row['family'] not in ('WAV', 'AIFF', 'FLAC') and row['codec'] != 'alac': continue
        depth = row['depth']
        frames = 1 if row.get('mode') == 'one-frame' else row['frames']
        values = signal(frames, row['channels'], depth, row.get('mode', 'pattern'))
        raw = output.read_bytes()
        assert len(raw) == len(values) * 8, row['id']
        actual = struct.unpack('<' + 'd' * len(values), raw)
        expected = [x / (2 ** (depth - 1)) for x in values]
        if row['codec'] in ('float', 'fl32'):
            expected = [struct.unpack('<f', struct.pack('<f', v))[0] for v in expected]
        assert actual == tuple(expected), row['id']
        exact += 1
    # Directly reproduce the original raw-32 bug and prove the patch retains the
    # compressed >32-bit guard. The generated packet is an uncompressed CPE.
    source = OUTPUT / 'M4A-alac-8000-2ch-32bit.m4a'
    old = HERE.parents[1] / 'tools/ffmpeg/ffmpeg-unmodified-9.1'
    old_result = subprocess.run([str(old), '-v', 'error', '-i', str(source), '-f', 'null', '-'],
                                capture_output=True)
    assert old_result.returncode != 0
    assert b'Not yet implemented' in old_result.stderr
    raw = bytearray(source.read_bytes())
    payload = raw.index(b'mdat') + 4
    assert raw[payload] >> 5 == 1, 'Expected stereo channel-pair element'
    assert raw[payload + 2] & 2, 'Expected uncompressed frame'
    raw[payload + 2] &= ~2
    invalid = OUTPUT / 'alac-compressed-33bit-guard.m4a'
    write_owned(invalid, bytes(raw))
    result = subprocess.run([str(g.ffmpeg), '-v', 'error', '-i', str(invalid), '-f', 'null', '-'],
                            capture_output=True)
    assert result.returncode != 0 and b'Not yet implemented' in result.stderr
    # The old encoder/decoder pair shares a Rice-history error. Cross-decoding
    # isolates it; a self round trip alone cannot qualify these two fixtures.
    correction = json.loads((HERE / 'regression/alac.json').read_text())
    prior = HERE.parents[1] / 'tools/ffmpeg/ffmpeg-pre-rice-fix-9.1'
    for row in correction:
        old_source = HERE / 'regression' / (HERE / row['file']).name
        assert digest(old_source) == row['sha256']
        current = next(r for r in rows if r['id'] == row['id'])
        for binary, encoded, expected in ((prior, HERE / current['file'], current['oracle_sha256']),
                                           (g.ffmpeg, old_source, row['oracle_sha256'])):
            out = OUTPUT / 'alac-rice-cross-decode.f64le'
            cross = subprocess.run([str(binary), '-v', 'error', '-nostdin', '-y', '-i', str(encoded),
                                    '-c:a', 'pcm_f64le', '-f', 'f64le', str(out)], capture_output=True)
            assert cross.returncode != 0 or digest(out) != expected, row['id']
    print(f'PASS {decoded} unchanged independently decoded hashes, {exact} exact known-source PCM comparisons.')
    print('PASS original FFmpeg reproduces raw-32 failure; patched raw-32 succeeds; compressed 33-bit guard still rejects.')
    print('PASS Rice-history cross-decode controls fail as intended for both preserved incompatible fixtures; corrected native oracles match known PCM.')
    print('No plugin import, native host, listening or performance claim.')


if __name__ == '__main__':
    main()
