#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Check and summarize one bundle_transport_probe --stress trace."""
from collections import Counter
import json
from pathlib import Path
import struct
import sys

RATE, BLOCK, CALLS, PLAYING = 48000, 128, 8250, 7875
STAMP = struct.Struct('<11Q')


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def classify(ticks, cpu_ns, extra, numer, denom):
    """Elapsed always decides lateness. Allow 1 µs thread clock uncertainty."""
    budget = BLOCK * 10**9 * denom
    scale = 4 * RATE
    if ticks * numer * scale < budget:
        return 'within'
    if (cpu_ns + 1000) * denom * scale < budget:
        return 'gap'
    if ((cpu_ns - 1000) * denom - extra * numer) * scale >= budget:
        return 'cpu'
    return 'uncertain'


def distribution(values):
    ordered = sorted(values)
    return {name: ordered[(len(ordered)*pct-1)//1000]
            for name, pct in [('p50', 500), ('p99', 990), ('p999', 999), ('max', 1000)]}


def analyze(meta, raw):
    mode, num, den = meta['mode'], meta['numer'], meta['denom']
    require(meta['scope'] == 'sdk-stress' and mode in ('default', 'realtime', 'burst'),
            'invalid scope or mode')
    require((meta['rate'], meta['block_frames'], meta['callbacks'], meta['playing']) ==
            (RATE, BLOCK, CALLS, PLAYING) and len(raw) == STAMP.size * CALLS, 'coverage')
    require(type(num) is int and type(den) is int and num > 0 and den > 0, 'timebase')
    period = BLOCK * 10**9 * den // (RATE * num)
    expected = period // 2 if mode == 'realtime' else 0
    require(period >= 4 and meta['period'] == period and
            meta['requested'] == (period // 4 if expected else 0) and
            meta['policy_before'] == meta['policy_after'] == expected, 'policy')
    elapsed, cpu, wakes, misses = [], [], [], []
    previous = previous_cpu = whole = period_late = 0
    for i, row in enumerate(STAMP.iter_unpack(raw)):
        index, target, wake, before, start, end, after, c0, c1, first, last = row
        if i == 0:
            epoch = target
        require(index == i and 0 < wake and previous <= wake <= before <= start < end <= after and
                0 < c0 < c1 and previous_cpu <= c0 and max(first, last) < 2**32, 'clock order')
        previous, previous_cpu = after, c1
        if mode != 'burst':
            require(0 < epoch and target == epoch + i * BLOCK * 10**9 * den // (RATE*num)
                    and wake >= target, 'pacing')
            wakes.append(wake-target)
            period_late += (end-epoch) * RATE * num >= (i+1) * BLOCK * 10**9 * den
        else:
            require(target == 0, 'unpaced')
        ticks, ns = end-start, c1-c0
        extra = after-before-ticks
        require((ns-1000)*den <= (ticks+extra)*num, 'thread clock range')
        kind = classify(ticks, ns, extra, num, den)
        elapsed.append(ticks)
        cpu.append(ns)
        whole += ticks * RATE * num >= BLOCK * 10**9 * den
        if kind != 'within':
            misses.append(dict(call=i, ticks=ticks, cpu_ns=ns, extra_ticks=extra,
                               first=first, last=last, kind=kind))
    return dict(scope='sdk-stress', mode=mode, calls=CALLS, late=len(misses),
                breakdown=Counter(m['kind'] for m in misses), whole=whole,
                elapsed_ticks=distribution(elapsed), thread_ns=distribution(cpu),
                wake_delay_ticks=distribution(wakes) if wakes else None,
                finished_after_period=period_late if wakes else None, misses=misses)


if __name__ == '__main__':
    info, trace = map(Path, sys.argv[1:])
    print(json.dumps(analyze(json.loads(info.read_bytes()), trace.read_bytes()), indent=2))
