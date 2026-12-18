"""Fixed container-declared end trimming for independent FFmpeg Vorbis output.

The short-stream fixtures have one audio page. FFmpeg 9.1 returns their padded
last block, and its chain decoder also carries boundary samples across links.
Decode each complete logical stream independently and retain [0, EOS granule).
No plugin output, waveform comparison or alignment search is used here.
"""
import hashlib
import struct


def links(data):
    begin = position = 0
    while position < len(data):
        assert data[position:position + 4] == b'OggS'
        assert len(data) - position >= 27
        count = data[position + 26]
        assert len(data) - position >= 27 + count
        size = 27 + count + sum(data[position + 27:position + 27 + count])
        assert size <= len(data) - position
        end = position + size
        if data[position + 5] & 4:
            granule = struct.unpack_from('<Q', data, position + 6)[0]
            assert 0 < granule < 2**63
            yield data[begin:end], granule
            begin = end
        position = end
    assert begin == len(data), 'Incomplete logical stream'


def decode(generator, source, output, channels):
    # Preserve the unadjusted whole-file oracle as diagnostic evidence.
    raw = output.with_suffix(output.suffix + '.raw-ffmpeg')
    output.replace(raw)
    record = {'raw_file': str(raw.relative_to(source.parent.parent)),
              'raw_sha256': hashlib.sha256(raw.read_bytes()).hexdigest(),
              'raw_frames': raw.stat().st_size // (8 * channels), 'links': []}
    with output.open('wb') as retained:
        for index, (data, granule) in enumerate(links(source.read_bytes())):
            link = source.parent / 'oracle-link.ogg'
            decoded = source.parent / 'oracle-link.f64le'
            link.write_bytes(data)
            generator.run([generator.ffmpeg, '-hide_banner', '-loglevel', 'error', '-nostdin', '-y',
                           '-c:a', 'vorbis', '-i', link, '-map', '0:a:0', '-vn',
                           '-c:a', 'pcm_f64le', '-f', 'f64le', decoded])
            pcm = decoded.read_bytes()
            assert len(pcm) % (8 * channels) == 0 and len(pcm) >= granule * 8 * channels
            retained.write(pcm[:granule * 8 * channels])
            record['links'].append({'index': index, 'encoded_sha256': hashlib.sha256(data).hexdigest(),
                                    'raw_sha256': hashlib.sha256(pcm).hexdigest(),
                                    'raw_frames': len(pcm) // (8 * channels),
                                    'valid_start': 0, 'valid_end': granule})
    return record
