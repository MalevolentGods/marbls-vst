#!/usr/bin/env python3
"""Build contract edge fixtures in owned storage after generate.py --large."""
import argparse
import json
from pathlib import Path
import shutil
import struct
from generate import Generator, HERE, OUTPUT, RATES, aiff, digest, signal, wav, write_owned


def ogg_crc(data):
    crc = 0
    for byte in data:
        crc ^= byte << 24
        for _ in range(8):
            crc = ((crc << 1) ^ (0x04c11db7 if crc & 0x80000000 else 0)) & 0xffffffff
    return crc


def ogg_edit(data, *, serial=None, last_granule=None):
    result = bytearray(data)
    position = 0
    while position < len(result):
        assert result[position:position + 4] == b'OggS'
        segments = result[position + 26]
        size = 27 + segments + sum(result[position + 27:position + 27 + segments])
        if serial is not None: struct.pack_into('<I', result, position + 14, serial)
        if last_granule is not None and result[position + 5] & 4:
            struct.pack_into('<Q', result, position + 6, last_granule)
        result[position + 22:position + 26] = b'\0' * 4
        struct.pack_into('<I', result, position + 22, ogg_crc(result[position:position + size]))
        position += size
    assert position == len(result)
    return bytes(result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--local-music', type=Path, help='Optional authorized Reflections source directory')
    args = parser.parse_args()
    generator = Generator()
    observed = json.loads((OUTPUT / 'observed.json').read_text())
    originals = {x['id']: x for x in observed}
    rows = []

    def derivative(name, parent, data, expected='accept', reason=None, extension=None):
        base = originals[parent]
        ext = extension or Path(base['file']).suffix.removeprefix('.')
        path = OUTPUT / f'{name}.{ext}'
        write_owned(path, data)
        row = {k: base[k] for k in ('family', 'codec', 'rate', 'channels', 'depth')}
        row.update(id=name, expected=expected, derived_from=parent, recipe=reason)
        if expected == 'accept': record = generator.observe(row, path)
        else:
            record = {**row, 'status': 'GENERATED_NEGATIVE_FIXTURE', 'file': str(path.relative_to(HERE)),
                      'sha256': digest(path), 'bytes': path.stat().st_size,
                      'oracle': 'Contract must reject; parent has independently decoded content. FFmpeg leniency is not acceptance.',
                      'rights': base['rights']}
        rows.append(record)
        return path

    def data(parent): return (HERE / originals[parent]['file']).read_bytes()

    ai = 'AIFF-AIFF-48000-2ch-16bit'
    for rate in RATES:
        for channels in (1, 2):
            for depth in (8, 24):
                parent = f'AIFF-AIFF-{rate}-{channels}ch-{depth}bit'
                derivative(f'AIFF-sowt-{rate}-{channels}ch-{depth}bit', parent,
                           aiff(rate, channels, depth, signal(rate // 16, channels, depth), 'sowt'),
                           'reject', 'sowt is 16-bit little-endian; COMM depth conflicts', 'aifc')
    derivative('aiff-snd-alias', ai, data(ai), extension='snd', reason='Byte-identical AIFF in .snd')
    parent = 'WAV-pcm-48000-2ch-16bit'
    base = data(parent)
    derivative('wav-truncated-data', parent, base[:-1], 'reject', 'Data chunk exceeds EOF')
    derivative('wav-overflow-chunk', parent, base[:16] + struct.pack('<I', 0xffffffff) + base[20:], 'reject', 'Invalid fmt length')
    derivative('wav-zero-duration', parent, wav(48000, 2, 16, []), 'reject', 'No playable frames')
    derivative('wav-three-channels', parent, wav(48000, 3, 16, signal(3000, 3, 16)), 'reject', 'Non-FLAC multichannel')
    derivative('aiff-truncated-ssnd', ai, data(ai)[:-3], 'reject', 'FORM/SSND exceeds EOF')
    parent = 'FLAC-flac-48000-2ch-24bit'
    base = data(parent)
    derivative('flac-no-optional-md5', parent, base[:26] + b'\0' * 16 + base[42:], reason='Absent optional STREAMINFO MD5')
    derivative('flac-wrong-md5', parent, base[:26] + bytes([base[26] ^ 1]) + base[27:], 'reject', 'Incorrect present MD5')
    derivative('flac-bad-frame-crc', parent, base[:-1] + bytes([base[-1] ^ 1]), 'reject', 'Bad final CRC')
    derivative('flac-truncated-frame', parent, base[:-5], 'reject', 'Incomplete final frame')
    counts = int.from_bytes(base[18:26], 'big')
    derivative('flac-wrong-frame-count', parent, base[:18] + (counts + 1).to_bytes(8, 'big') + base[26:], 'reject', 'STREAMINFO total count mismatch')
    derivative('flac-no-optional-count', parent, base[:18] + (counts & ~((1 << 36) - 1)).to_bytes(8, 'big') + base[26:], reason='Absent optional sample count')
    parent = 'OGG-libvorbis-48000-2ch-32bit'
    base = data(parent)
    derivative('vorbis-bad-page-crc', parent, base[:-1] + bytes([base[-1] ^ 1]), 'reject', 'Payload bit flip without CRC update')
    derivative('vorbis-truncated-page', parent, base[:-5], 'reject', 'Missing page bytes')
    derivative('vorbis-invalid-final-granule', parent, ogg_edit(base, last_granule=(1 << 63) - 1), 'reject', 'Impossible final frame count, valid page CRC')
    derivative('vorbis-compatible-chain', parent, ogg_edit(base, serial=1) + ogg_edit(base, serial=2), reason='Two complete same-format logical streams')
    different = data('OGG-libvorbis-44100-1ch-32bit')
    derivative('vorbis-incompatible-chain', parent, ogg_edit(base, serial=1) + ogg_edit(different, serial=2), 'reject', 'Rate and channel count change between streams')
    parent = 'MP3-libmp3lame-48000-2ch-16bit-vbr'
    base = data(parent)
    derivative('mp3-wav-alias', parent, base, extension='wav', reason='Actual MPEG Layer III with misleading .wav')
    derivative('mp3-truncated-final-frame', parent, base[:-1], 'reject', 'Incomplete final MPEG frame')
    parent = 'AAC-aac-48000-2ch-16bit'
    base = data(parent)
    derivative('adts-truncated-frame', parent, base[:-1], 'reject', 'Incomplete ADTS final frame')
    derivative('adts-invalid-header', parent, b'\0\0' + base[2:], 'reject', 'Bad ADTS sync word')
    parent = 'M4A-alac-48000-2ch-24bit'
    # Freeze the pre-Rice-fix truncated stream to preserve its original hash.
    truncated = (HERE / 'regression/mp4-truncated-container.m4a').read_bytes()
    derivative('mp4-truncated-container', parent, truncated, 'reject', 'Atom length exceeds EOF')

    source = HERE / originals['WAV-pcm-48000-2ch-16bit']['file']
    ff = [generator.ffmpeg, '-hide_banner', '-loglevel', 'error', '-nostdin', '-y']

    def transcode(name, options, family, codec, expected='accept', reason=''):
        path = OUTPUT / name
        # Ogg serials and encrypted MP4 initialization vectors vary between runs.
        frozen = HERE / 'regression' / name
        if frozen.is_file():
            write_owned(path, frozen.read_bytes())
        else:
            generator.run([*ff, *options, path])
        row = dict(id=path.stem, family=family, codec=codec, rate=48000, channels=2,
                   depth=16, expected=expected, recipe=reason)
        if expected == 'accept': rows.append(generator.observe(row, path))
        else:
            rows.append({**row, 'status': 'GENERATED_NEGATIVE_FIXTURE',
                         'file': str(path.relative_to(HERE)), 'sha256': digest(path),
                         'bytes': path.stat().st_size, 'rights': 'Project-authored test signal; AGPL-3.0-only'})

    transcode('mp3-riff-wrapper.wav', ['-i', source, '-c:a', 'libmp3lame'], 'MP3', 'mp3', reason='MPEG Layer III in RIFF/WAVE')
    transcode('mp3-without-gapless-metadata.mp3', ['-i', source, '-c:a', 'libmp3lame', '-write_xing', '0', '-id3v2_version', '0'], 'MP3', 'mp3', reason='No Xing/LAME; retain all decoded frames')
    transcode('ogg-flac-rejected.ogg', ['-i', source, '-c:a', 'flac'], 'OGG', 'flac', 'reject', 'Ogg FLAC is outside matrix')
    transcode('opus-rejected.opus', ['-i', source, '-c:a', 'opus', '-strict', '-2'], 'OGG', 'opus', 'reject', 'Opus is outside matrix')
    transcode('wav-adpcm-rejected.wav', ['-i', source, '-c:a', 'adpcm_ima_wav'], 'WAV', 'adpcm', 'reject', 'Excluded compressed PCM')
    transcode('mp4-two-audio-tracks.mp4', ['-i', source, '-map', '0:a', '-map', '0:a', '-c:a', 'aac'], 'M4A', 'aac', 'reject', 'Two audio tracks')
    transcode('mp4-protected-aac.mp4', ['-i', source, '-c:a', 'aac', '-encryption_scheme', 'cenc-aes-ctr',
              '-encryption_key', '00000000000000000000000000000000', '-encryption_kid', '11111111111111111111111111111111'],
              'M4A', 'aac', 'reject', 'Synthetic common-encryption fixture; fixed non-secret test key')
    transcode('mp4-video-only.mp4', ['-f', 'lavfi', '-i', 'color=c=black:s=16x16:r=10:d=0.1', '-c:v', 'mpeg4'],
              'M4A', 'none', 'reject', 'Zero audio tracks')

    # Structurally valid sparse PCM boundaries; full logical bytes are hashed and
    # independently decoded. Large oracles stay in ignored owned storage.
    for rate, extra in ((48000, 0), (48000, 1), (192000, 0), (192000, 1)):
        frames = rate * 300 + extra
        size = frames * 2 * 4
        path = OUTPUT / f'pcm-duration-{rate}-{frames}.wav'
        header = wav(rate, 2, 32, [])
        header = header[:4] + struct.pack('<I', size + len(header) - 8) + header[8:-4] + struct.pack('<I', size)
        write_owned(path, header)
        with path.open('ab') as stream: stream.truncate(len(header) + size)
        row = dict(id=path.stem, family='WAV', codec='pcm', rate=rate, channels=2, depth=32,
                   expected='reject_duration' if extra else 'accept', sparse=True,
                   recipe='300 seconds of valid silence, or one source frame over')
        rows.append(generator.observe(row, path))

    if args.local_music:
        add_music(generator, rows, ff, args.local_music)
    (OUTPUT / 'edge-observed.json').write_text(json.dumps(rows, indent=2) + '\n')
    (OUTPUT / 'edge-commands.json').write_text(json.dumps(generator.commands, indent=2) + '\n')
    print(f'Generated {len(rows)} edge fixtures.')


def add_music(generator, rows, ff, directory):
    # User selected these originals and explicitly authorized local qualification.
    # No originals or excerpts are included in tracked sources or uploaded.
    music = []
    for original in sorted(directory.glob('Reflections - 5.*')):
        if original.suffix.lower() not in ('.wav', '.mp3'): continue
        before = digest(original)
        destination = OUTPUT / ('owned-reflections-original' + original.suffix.lower())
        if destination.is_symlink(): raise ValueError('Refusing redirected music copy')
        shutil.copyfile(original, destination)
        assert digest(destination) == before and digest(original) == before
        music.append({'original_path': str(original), 'original_sha256': before,
                      'copy': str(destination.relative_to(HERE)), 'copy_sha256': before,
                      'rights': 'User states ownership; authorized local tests in this chat on 2026-11-30; no redistribution permission inferred',
                      'listener': 'oberon (user-selected human listener)', 'listening_status': 'PENDING'})
    excerpt = OUTPUT / 'owned-reflections-30s.wav'
    generator.run([*ff, '-ss', '30', '-i', directory / 'Reflections - 5.wav', '-t', '30', '-c:a', 'pcm_s32le', excerpt])
    probe = json.loads(generator.run([generator.ffprobe, '-v', 'error', '-show_streams', '-of', 'json', excerpt]))['streams'][0]
    row = dict(id='owned-reflections-30s', family='WAV', codec='pcm', rate=int(probe['sample_rate']),
               channels=probe['channels'], depth=32, expected='accept', recipe='User-owned WAV excerpt, seconds 30 through 60')
    music_record = generator.observe(row, excerpt)
    music_record['rights'] = music[0]['rights']
    rows.append(music_record)
    (HERE / 'musical-material.json').write_text(json.dumps({'originals': music, 'excerpt': music_record,
        'scope': 'User-selected Reflections material; no claim of separate isolated drum/vocal/field listening completion'}, indent=2) + '\n')


if __name__ == '__main__':
    main()
