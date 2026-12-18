# SPDX-License-Identifier: AGPL-3.0-only
"""Exercise the external SDK host without relying on scheduler performance."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

probe, bundle = map(Path, sys.argv[1:])
with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    state, wav, trace = (root/name for name in ('empty.bin', 'audio.wav', 'calls.bin'))
    subprocess.run([probe, '--empty-state', bundle, state], check=True)
    def trial(mode):
        return subprocess.run([probe, '--stress', mode, bundle, state, wav, trace],
                              capture_output=True, text=True, timeout=30)

    assert trial('unknown').returncode and not wav.exists() and not trace.exists()
    result = trial('burst')
    assert result.returncode == 0, result.stderr
    meta = json.loads(result.stdout)
    assert meta['mode'] == 'burst' and meta['scope'] == 'sdk-stress'
    assert meta['callbacks'] == 8250 and meta['policy_before'] == meta['policy_after'] == 0
    assert len(wav.read_bytes()) == 44 + 1056000*8 and not any(wav.read_bytes()[44:])
    raw = trace.read_bytes()
    assert len(raw) == 8250*11*8
    for n, row in enumerate(struct.iter_unpack('<11Q', raw)):
        i, target, wake, before, start, end, after, c0, c1, first, last = row
        assert i == n and target == 0 and 0 < wake <= before <= start < end <= after
        assert 0 < c0 <= c1 and max(first, last) < 2**32
    assert trial('burst').returncode and trace.read_bytes() == raw
    wav.unlink()
    assert trial('default').returncode and trace.read_bytes() == raw
print('PASS SDK stress interface, full callback coverage, silence and output preservation')

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'scripts'))
from sdk_stress import analyze, classify

# 16,000 ticks fail, regardless of thread time. Include clock uncertainty and
# the full outer clock bracket before attributing a miss to CPU execution.
assert classify(15999, 665000, 0, 125, 3) == 'within'
assert classify(16000, 640000, 0, 125, 3) == 'gap'
assert classify(16000, 667000, 20, 125, 3) == 'uncertain'
assert classify(16100, 668000, 2, 125, 3) == 'cpu'
assert classify(16100, 668000, 40, 125, 3) == 'uncertain'
assert classify(666666, 665000, 0, 1, 1) == 'within'
assert classify(666667, 665000, 0, 1, 1) == 'gap'
assert analyze(meta, raw)['calls'] == 8250
for info, data in [(dict(meta, mode='realtime'), raw), (dict(meta, policy_after=1), raw),
                   (dict(meta, scope='Live'), raw), (meta, raw[:-1]), (meta, raw[88:]),
                   (meta, raw[:88]+raw[:-88]), (dict(meta, callbacks=1), raw[:88])]:
    try:
        analyze(info, data)
    except ValueError:
        continue
    raise AssertionError('invalid trace accepted')
print('PASS strict deadline, CPU uncertainty, policy and trace integrity')

# Deterministic clock replay exercises the paced and real-time paths without
# requiring a policy grant on the machine running CTest.
info = dict(meta, mode='realtime', numer=125, denom=3, period=64000,
            requested=16000, policy_before=32000, policy_after=32000)
paced = bytearray()
for i in range(8250):
    target = (i+1)*64000
    start = target + (65000 if i == 10 else 2000)
    end = start + (16000 if i == 5 else 240)
    c0 = (i+1)*20000
    paced.extend(struct.pack('<11Q', i, target, start-2, start-1, start, end, end+1,
                             c0, c0+10000, 2, 2))
stats = analyze(info, paced)
assert stats['late'] == stats['finished_after_period'] == 1
assert stats['misses'][0]['call'] == 5 and stats['breakdown'] == {'gap': 1}
assert stats['whole'] == 0 and stats['wake_delay_ticks']['max'] == 64998
struct.pack_into('<Q', paced, 88+8, 127999)
try:
    analyze(info, paced)
except ValueError:
    pass
else:
    raise AssertionError('invalid absolute cadence accepted')
print('PASS independent wake, process and period accounting')
