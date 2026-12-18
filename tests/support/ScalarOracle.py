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
