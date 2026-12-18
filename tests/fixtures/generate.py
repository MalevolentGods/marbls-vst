#!/usr/bin/env python3
"""Deterministic test-only fixture recipes; never reads the user's recordings.

Outputs live under tests/fixtures/generated (ignored). --large explicitly creates
sparse 2 GiB boundary containers and hashes their complete logical contents.
Every accepted file is independently decoded with the pinned native FFmpeg tool.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
OUTPUT = HERE / 'generated'
RATES = (8000, 22050, 44100, 48000, 96000, 192000)


def digest(path):
    result = hashlib.sha256()
    with path.open('rb') as stream:
        while data := stream.read(1024 * 1024):
            result.update(data)
    return result.hexdigest()


def write_owned(path, data):
    # Refuse redirection outside this task's fixture directory.
    if path.is_symlink() or not path.resolve().is_relative_to(OUTPUT.resolve()):
        raise ValueError(f'Unowned fixture destination: {path}')
    path.write_bytes(data)


def signal(frames, channels, depth=32, kind='pattern'):
    values = []
    state = 0x5a17c0de
    extrema = (0, 1, -1, 2, -2, (1 << (depth - 1)) - 1, -(1 << (depth - 1)))
    for frame in range(frames):
        for channel in range(channels):
            state = (1664525 * state + 1013904223) & 0xffffffff
            value = (state >> (33 - depth)) - (1 << (depth - 2))
            if frame < len(extrema):
                value = extrema[(frame + channel) % len(extrema)]
            if kind == 'silence': value = 0
            if kind == 'constant': value = 1 << (depth - 3)
            if kind == 'impulses': value = (1 << (depth - 2)) if frame == channel * 17 else 0
            values.append(value)
    return values


def pcm(values, depth, floating=False, endian='little', unsigned8=False):
    if floating:
        return b''.join(struct.pack('<f' if endian == 'little' else '>f', x / 2147483648.)
                        for x in values)
    return b''.join((x + 128).to_bytes(1, 'little') if depth == 8 and unsigned8 else
                    x.to_bytes(depth // 8, endian, signed=True) for x in values)


def chunk(tag, data, endian='little'):
    return tag + len(data).to_bytes(4, endian) + data + (b'\0' if len(data) & 1 else b'')


def wav(rate, channels, depth, values, floating=False, odd_chunk=False):
    payload = pcm(values, depth, floating, unsigned8=True)
    align = channels * depth // 8
    fmt = struct.pack('<HHIIHH', 3 if floating else 1, channels, rate, rate * align, align, depth)
    body = b'WAVE' + chunk(b'fmt ', fmt)
    if floating: body += chunk(b'fact', struct.pack('<I', len(values) // channels))
    if odd_chunk: body += chunk(b'JUNK', b'odd')
    body += chunk(b'data', payload)
    return b'RIFF' + struct.pack('<I', len(body)) + body


def extended80(rate):
    exponent = rate.bit_length() - 1
    return struct.pack('>HQ', exponent + 16383, rate << (63 - exponent))


def aiff(rate, channels, depth, values, compression=None):
    floating = compression == 'fl32'
    data = pcm(values, depth, floating, 'little' if compression == 'sowt' else 'big')
    comm = struct.pack('>HIH', channels, len(values) // channels, depth) + extended80(rate)
    body = b'AIFC' if compression else b'AIFF'
    if compression:
        body += chunk(b'FVER', struct.pack('>I', 0xA2805140), 'big')
        comm += compression.encode() + b'\0\0'  # empty, padded Pascal name
    body += chunk(b'COMM', comm, 'big') + chunk(b'SSND', b'\0' * 8 + data, 'big')
    return b'FORM' + struct.pack('>I', len(body)) + body


def recipes():
    rows = []

    def add(family, codec, rate, channels, depth, extension, **extra):
        key = f'{family}-{codec}-{rate}-{channels}ch-{depth}bit'
        if extra.get('mode'): key += '-' + extra['mode']
        rows.append(dict(id=key, family=family, codec=codec, rate=rate,
                         channels=channels, depth=depth, extension=extension,
                         frames=max(32, rate // 16), expected='accept', **extra))

    for rate in RATES:
        for channels in (1, 2):
            for depth in (8, 16, 24, 32):
                add('WAV', 'pcm', rate, channels, depth, 'wav')
            add('WAV', 'float', rate, channels, 32, 'wav')
            for depth in (8, 16, 24):
                add('AIFF', 'AIFF', rate, channels, depth, 'aiff')
                for compression in ('NONE', 'twos') + (('sowt',) if depth == 16 else ()):
                    add('AIFF', compression, rate, channels, depth, 'aifc')
            add('AIFF', 'fl32', rate, channels, 32, 'aifc')
            add('OGG', 'libvorbis', rate, channels, 32, 'ogg')
            for depth in (16, 24):
                add('M4A', 'alac', rate, channels, depth, 'm4a')
        for channels in range(1, 9):
            for depth in (8, 16, 24):
                add('FLAC', 'flac', rate, channels, depth, 'flac')
    for rate in (16000, 22050, 24000, 32000, 44100, 48000):
        for channels in (1, 2):
            for mode in ('cbr', 'vbr'):
                add('MP3', 'libmp3lame', rate, channels, 16, 'mp3', mode=mode,
                    mpeg='2' if rate < 32000 else '1')
    for rate in (8000, 22050, 44100, 48000, 96000):
        for channels in (1, 2):
            add('M4A', 'aac', rate, channels, 16, 'm4a')
            add('AAC', 'aac', rate, channels, 16, 'aac')
    for kind in ('silence', 'constant', 'impulses', 'one-frame', 'odd-chunk', 'nonfinite'):
        add('WAV', 'float' if kind == 'nonfinite' else 'pcm', 48000, 2, 32, 'wav', mode=kind)
    return rows


class Generator:
    def __init__(self):
        self.toolchain = json.loads((HERE / 'toolchain.json').read_text())
        self.ffmpeg = ROOT / self.toolchain['binaries']['ffmpeg']['path']
        self.ffprobe = ROOT / self.toolchain['binaries']['ffprobe']['path']
        for name, item in self.toolchain['binaries'].items():
            if digest(ROOT / item['path']) != item['sha256']:
                raise ValueError(f'Pinned {name} binary changed')
        self.flac = next(Path(x['path']) for x in self.toolchain['encoder_dependencies']
                         if Path(x['path']).name == 'flac')
        for item in self.toolchain['encoder_dependencies']:
            if digest(Path(item['path'])) != item['sha256']:
                raise ValueError(f'Pinned encoder dependency changed: {item["path"]}')
        self.commands = []
        OUTPUT.mkdir(exist_ok=True)

    def run(self, arguments):
        arguments = [str(x) for x in arguments]
        self.commands.append(arguments)
        result = subprocess.run(arguments, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if result.returncode:
            raise RuntimeError(f'{arguments!r}\n{result.stderr.decode(errors="replace")}')
        return result.stdout

    def encode(self, row):
        path = OUTPUT / (row['id'] + '.' + row['extension'])
        rate, channels, depth = (row[x] for x in ('rate', 'channels', 'depth'))
        frames = 1 if row.get('mode') == 'one-frame' else row['frames']
        values = signal(frames, channels, depth, row.get('mode', 'pattern'))
        family = row['family']
        if family == 'WAV':
            data = wav(rate, channels, depth, values, row['codec'] == 'float', row.get('mode') == 'odd-chunk')
            if row.get('mode') == 'nonfinite':
                offset = data.index(b'data') + 8
                data = data[:offset] + struct.pack('<6f', float('nan'), float('inf'), -float('inf'), -0., 1.25, -1.5) + data[offset + 24:]
            write_owned(path, data)
        elif family == 'AIFF':
            write_owned(path, aiff(rate, channels, depth, values, None if row['codec'] == 'AIFF' else row['codec']))
        elif family == 'FLAC':
            source = OUTPUT / 'encoder-input.raw'
            write_owned(source, pcm(values, depth))
            self.run([self.flac, '--silent', '--force', '--force-raw-format', '--endian=little',
                      '--sign=signed', f'--channels={channels}', f'--bps={depth}',
                      f'--sample-rate={rate}', '--no-padding', '-o', path, source])
        else:
            source = OUTPUT / 'encoder-input.wav'
            write_owned(source, wav(rate, channels, depth, values, depth == 32))
            options = ['-c:a', row['codec']]
            if family == 'MP3':
                options += ['-q:a', '3'] if row['mode'] == 'vbr' else ['-b:a', '64k' if rate < 32000 else '128k']
                options += ['-write_xing', '1']
            if row['codec'] == 'alac': options += ['-sample_fmt', 's16p' if depth == 16 else 's32p']
            if row['codec'] == 'aac': options += ['-b:a', '64k' if rate < 32000 else '128k']
            self.run([self.ffmpeg, '-hide_banner', '-loglevel', 'error', '-nostdin', '-y',
                      '-i', source, '-map_metadata', '-1', '-fflags', '+bitexact',
                      '-flags:a', '+bitexact', *options, path])
        return path

    def observe(self, row, path):
        # Tiny valid ADTS streams can score below FFmpeg's auto-probe threshold.
        # Select their declared demuxer, retaining normal decode/frame validation.
        input_format = ['-f', 'aac'] if row['family'] == 'AAC' else []
        probe = json.loads(self.run([self.ffprobe, '-v', 'error', *input_format,
                                    '-show_streams', '-show_format', '-of', 'json', path]))
        stream = next(s for s in probe['streams'] if s['codec_type'] == 'audio')
        if int(stream['sample_rate']) != row['rate'] or stream['channels'] != row['channels']:
            raise ValueError(f'Encoded attributes changed: {row["id"]}: {stream}')
        decoded = path.with_suffix(path.suffix + '.f64le')
        args = [self.ffmpeg, '-hide_banner', '-loglevel', 'error', '-nostdin', '-y', *input_format, '-i', path,
                '-map', '0:a:0', '-vn', '-c:a', 'pcm_f64le', '-f', 'f64le', decoded]
        self.run(args)
        trim = {'policy': 'FFmpeg native decoder/demuxer applies declared edit/skip metadata once; no search alignment',
                'additional_alignment_frames': 0, 'stream': stream}
        if row['family'] == 'OGG' and row['codec'] == 'libvorbis':
            from vorbis_oracle import decode
            trim['vorbis_fixed_granule'] = decode(self, path, decoded, row['channels'])
            trim['policy'] = 'Independent native FFmpeg decode per logical stream; retain [0, EOS granule); no search alignment'
        if row['id'] in ('mp3-riff-wrapper', 'mp3-without-gapless-metadata'):
            trim['apple_mp3_decoder_lead_frames'] = 529
            trim['apple_mp3_tail'] = 'AudioConverter preserves the raw frame count with 529 zero tail frames; validated explicitly, no search alignment'
        frame_bytes = 8 * row['channels']
        assert decoded.stat().st_size % frame_bytes == 0
        return {**row, 'status': 'GENERATED_AND_INDEPENDENTLY_DECODED',
                'file': str(path.relative_to(HERE)), 'bytes': path.stat().st_size,
                'sha256': digest(path), 'oracle_file': str(decoded.relative_to(HERE)),
                'oracle_sha256': digest(decoded), 'oracle_frames': decoded.stat().st_size // frame_bytes,
                'oracle_format': 'interleaved little-endian float64 at source rate, all source channels',
                'oracle_decoder': stream['codec_name'],
                'oracle_input_format': input_format,
                'trim': trim,
                'rights': 'Project-authored deterministic test signal; AGPL-3.0-only',
                'tolerance': {'lossless': 'one source quantization step; float 1e-6',
                              'lossy_normalized_rms': 0.001, 'silence_absolute_rms': 1e-6}}

    def large(self, video=False, over=False):
        # MP4 permits odd-sized free boxes. The one-byte-over container remains
        # structurally valid, isolating the source-byte cap from codec rejection.
        source = OUTPUT / 'large-source.wav'
        write_owned(source, wav(48000, 2, 16, signal(4800, 2, 16)))
        path = OUTPUT / f'boundary-{2**31 + int(over)}-{"video" if video else "audio"}.mp4'
        args = [self.ffmpeg, '-hide_banner', '-loglevel', 'error', '-nostdin', '-y', '-i', source]
        if video:
            args += ['-f', 'lavfi', '-i', 'color=c=black:s=16x16:r=10:d=0.1', '-c:v', 'mpeg4', '-shortest']
        self.run([*args, '-c:a', 'alac', '-map_metadata', '-1', path])
        original = path.stat().st_size
        padding = 2**31 + int(over) - original
        with path.open('ab') as stream:
            stream.write(struct.pack('>I4s', padding, b'free'))
            stream.truncate(2**31 + int(over))
        row = dict(id=path.stem, family='M4A', codec='alac', rate=48000, channels=2, depth=16,
                   expected='reject_source_size' if over else 'accept', sparse=True, video=video)
        return self.observe(row, path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--large', action='store_true')
    parser.add_argument('--limit', type=int, help='development probe only; never completes fixture acceptance')
    args = parser.parse_args()
    generator = Generator()
    rows = recipes()
    results = []
    for index, row in enumerate(rows[:args.limit] if args.limit else rows):
        results.append(generator.observe(row, generator.encode(row)))
        if index % 50 == 0: print(f'Generated/decoded {index + 1}/{len(rows)}', flush=True)
    if args.large:
        for video in (False, True):
            for over in (False, True): results.append(generator.large(video, over))
    (OUTPUT / 'observed.json').write_text(json.dumps(results, indent=2) + '\n')
    (OUTPUT / 'commands.json').write_text(json.dumps(generator.commands, indent=2) + '\n')
    print(f'Wrote {len(results)} observed records; fixture qualification still requires coverage review.')


if __name__ == '__main__':
    main()
