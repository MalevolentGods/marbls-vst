#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Independent, bounded-memory playback model; no production DSP imports."""
import functools
import itertools
import math
import mmap
import struct
from pathlib import Path

RATE = 48000
ONSET = RATE
TOLERANCE = 1e-5


def require(condition, message):
    if not condition:
        raise ValueError(message)


@functools.lru_cache(maxsize=1)
def kernel():
    # Independent evaluation of the documented Kaiser/sinc definition. Integer
    # zeros are exact; the table is interpolated at the declared 1/1024 spacing.
    def bessel(x):
        terms = [1.0]
        for order in range(1, 80):
            terms.append(terms[-1] * (x * x / 4) / (order * order))
            if terms[-1] < 1e-18:
                break
        return math.fsum(terms)
    denominator = bessel(8.6)
    values = []
    for index in range(16385):
        x = index / 1024
        sinc = (math.sin(math.pi*x)/(math.pi*x) if index % 1024 else float(index == 0))
        values.append(sinc * bessel(8.6 * math.sqrt(max(0, 1-x*x/256))) / denominator)
    return values


def weight(distance):
    coordinate = abs(distance) * 1024
    if coordinate >= 16384:
        return 0.0
    index = int(coordinate)
    table = kernel()
    return table[index] + (table[index+1]-table[index])*(coordinate-index)


def expected_frames(payload, state, total_frames):
    """Yield stereo frames, including fixed leading/trailing silence."""
    frames, channels = state['frames'], state['channels']
    step = state['rate'] / RATE
    count = math.ceil(frames / step)
    require(total_frames >= ONSET + count, 'render truncates sample')
    scale = max(1.0, step)
    taps = math.ceil(32*scale)
    fade = min(240.0, count/2)
    ceiling, gain = 10**(-1/20), 10**(-12/20)
    offset = state['payload_offset']
    integer = state['storage'] == 0
    require(state['storage'] in (0, 1) and channels in (1, 2), 'unsupported PCM')
    with Path(payload).open('rb') as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as pcm:
        require(offset+frames*channels*4 == len(pcm), 'payload extent mismatch')
        # Zero extension, normalized interpolation, fades, gain and tanh all map
        # exact zero to zero. Inspect every payload byte in bounded chunks before
        # using this identity; fixture names/metadata never imply silent content.
        if all(not any(pcm[start:min(start+65536,len(pcm))])
               for start in range(offset,len(pcm),65536)):
            yield from itertools.repeat((0.0,0.0),total_frames)
            return
        def source(frame, channel):
            v = struct.unpack_from('<i' if integer else '<f', pcm, offset+(channel*frames+frame)*4)[0]
            return v / 2147483648 if integer else v
        for _ in range(ONSET):
            yield (0.0, 0.0)
        for n in range(count):
            if count <= 1 or n == 0 or n == count-1:
                yield (0.0, 0.0)
                continue
            envelope = (1-math.cos(math.pi*min(1, n/fade, (count-1-n)/fade)))/2
            position = n*step
            first = math.ceil(position-16*scale)
            weights = [weight((position-(first+i))/scale) for i in range(taps)]
            denominator = math.fsum(weights)
            values = []
            for channel in range(channels):
                value = math.fsum(w*source(first+i, channel) for i, w in enumerate(weights)
                                  if 0 <= first+i < frames) / denominator
                values.append(value)
            if channels == 1:
                values = [values[0]/math.sqrt(2)]*2
            result = tuple(ceiling*math.tanh(v*envelope*gain/ceiling) for v in values)
            require(all(math.isfinite(v) for v in result), 'non-finite reference PCM')
            yield result
        for _ in range(total_frames-ONSET-count):
            yield (0.0, 0.0)


def wave_info(path):
    """Validate RIFF structure without loading audio into memory."""
    size = Path(path).stat().st_size
    with Path(path).open('rb') as f:
        header = f.read(12)
        require(len(header)==12 and header[:4]==b'RIFF' and header[8:]==b'WAVE', 'expected RIFF WAV')
        require(struct.unpack_from('<I', header, 4)[0]+8==size, 'truncated/trailing WAV')
        chunks = {}
        while f.tell() < size:
            head = f.read(8)
            require(len(head)==8, 'truncated chunk header')
            tag, length = struct.unpack('<4sI', head)
            position = f.tell()
            require(position+length+(length%2)<=size, 'truncated WAV chunk')
            if tag in (b'fmt ', b'data'):
                require(tag not in chunks, 'duplicate WAV chunk')
                chunks[tag] = (position, length)
            f.seek(length+(length%2), 1)
        require(b'fmt ' in chunks and b'data' in chunks, 'missing WAV chunk')
        f.seek(chunks[b'fmt '][0]); fmt = f.read(min(chunks[b'fmt '][1], 40))
        require(len(fmt)>=16, 'short fmt chunk')
        encoding, channels, rate, byte_rate, alignment, bits = struct.unpack_from('<HHIIHH', fmt)
        if encoding == 65534:
            require(len(fmt)==40 and struct.unpack_from('<H', fmt, 16)[0]==22 and
                    struct.unpack_from('<H', fmt, 18)[0]==32 and
                    fmt[24:]==bytes.fromhex('0300000000001000800000aa00389b71'), 'unsupported extensible WAV')
            encoding = 3
        require((encoding, channels, rate, byte_rate, alignment, bits)==(3, 2, RATE, RATE*8, 8, 32),
                'expected stereo float32 WAV at 48000 Hz')
        require(chunks[b'data'][1]%8==0, 'partial WAV frame')
        return {'offset': chunks[b'data'][0], 'frames': chunks[b'data'][1]//8}


def compare(path, payload, state, total_frames):
    info = wave_info(path)
    require(info['frames']==total_frames, 'wrong render length')
    expected = expected_frames(payload, state, total_frames)
    event_end = ONSET + math.ceil(state['frames']/(state['rate']/RATE))
    maximum = square = peak = 0.0
    silence = True
    with Path(path).open('rb') as f:
        f.seek(info['offset'])
        for start in range(0, total_frames, 4096):
            count = min(4096, total_frames-start)
            actual = struct.unpack('<'+str(count*2)+'f', f.read(count*8))
            reference = itertools.chain.from_iterable(itertools.islice(expected, count))
            for index, (a, b) in enumerate(zip(actual, reference)):
                require(math.isfinite(a), 'non-finite export')
                error = abs(a-b); maximum = max(maximum, error); square += error*error; peak = max(peak, abs(a))
                frame = start+index//2
                if frame < ONSET or frame >= event_end:
                    silence &= a == 0
    return {'status': 'PASS' if maximum <= TOLERANCE and silence else 'FAIL',
            'maximum_absolute_error': maximum, 'rms_error': math.sqrt(square/(total_frames*2)),
            'peak': peak, 'silence_exact': silence, 'frames': total_frames, 'event_frames': event_end-ONSET,
            'onset_frame': ONSET, 'tolerance': TOLERANCE, 'alignment_search': False, 'gain_fit': False}
