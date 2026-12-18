#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Render original four-second sources. No external recordings or plugins."""
import argparse
import hashlib
import io
import json
import math
from pathlib import Path
import random
import struct
import wave

RATE = 48000
N = 4 * RATE
sin, tau, exp = math.sin, math.tau, math.exp


def chord():
    # D minor ninth, slowly beating partials, with independent swell times.
    out = [0.] * N
    for i, f in enumerate([146.832, 220., 261.626, 329.628, 349.228]):
        for n in range(N):
            t = n / RATE
            a = tau * f * t + i + .13 * sin(t * (4 + i / 5))
            out[n] += (.76 + .24 * sin(2.1*t+i)) * (
                sin(a) + .53*sin(a*1.0027) + .22*sin(2*a) + .09*sin(3*a))
    return out


def pluck():
    out = [0.] * N
    # The same fundamental at different velocities leaves room for lane pitch.
    for i, velocity in enumerate([1., .54, .86, .65, .9, .4, .78, .6]):
        start = i * RATE // 2
        for n in range(min(RATE, N-start)):
            t = n / RATE
            a = tau * 293.665 * t
            out[start+n] += velocity * (1-exp(-900*t)) * exp(-5*t) * (
                sin(a) + .34*sin(2.002*a) + .21*sin(3.996*a) + .23*exp(-12*t)*sin(5.4*a))
    return out


def voice():
    rng = random.Random(73)
    out = []
    phase = 0.
    vowels = [(730,1090,2440), (300,870,2240), (530,1840,2480), (320,2100,2930)]
    for k in [0, 2, 1, 3, 0, 1, 2, 3]:
        # Formant peaks shape the harmonic series of a vibrato oscillator.
        weights = [sum(gain * exp(-.5*((h*220-centre)/width)**2)
                       for centre, width, gain in zip(vowels[k], (108,145,185), (1,.52,.28)))
                   for h in range(1, 16)]
        for n in range(RATE//2):
            t = n/RATE
            phase += tau*220*(1+.006*sin(32*t)-.03*exp(-34*t))/RATE
            tone = sum(w*sin(phase*h) for h,w in enumerate(weights,1))
            env = (1-exp(-65*t)) * min(1, (.5-t)*12)
            out.append(env * (tone + (.016+.13*exp(-24*t))*rng.uniform(-1,1)))
    return out


def drums():
    out = [0.] * N
    rng = random.Random(41)
    for step in range(32):
        start = step * RATE // 8
        kick = step in (0, 3, 7, 10, 16, 19, 22, 26, 29)
        snare = 1 if step % 8 == 4 else .33 if step in (6, 11, 15, 23, 30) else 0
        hat = .24 if step % 4 == 2 else .14 if step % 2 == 0 else .065
        previous = 0.
        for n in range(min(N-start, RATE//3)):
            t = n/RATE
            noise = rng.uniform(-1, 1)
            hit = hat*(noise-previous)*exp(-t*(13 if step in (14, 30) else 55))
            previous = noise
            if kick:
                hit += exp(-13*t)*sin(tau*(52*t+2.8*(1-exp(-66*t))))
            if snare:
                hit += snare*(.68*noise*exp(-19*t)+.39*sin(tau*183*t)*exp(-27*t))
            out[start+n] += hit
    return out


def render(recipe):
    audio = recipe()
    gain = 24000 / max(map(abs, audio))
    data = [round(gain*v*min(1, i/96, (N-1-i)/480)) for i,v in enumerate(audio)]
    output = io.BytesIO()
    with wave.open(output, 'wb') as writer:
        writer.setparams((1, 2, RATE, N, 'NONE', 'not compressed'))
        writer.writeframes(struct.pack('<%dh' % N, *data))
    return output.getvalue()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('output', type=Path)
    parser.add_argument('--update-hashes', action='store_true')
    args = parser.parse_args()
    sounds = {f.__name__:render(f) for f in (chord, pluck, voice, drums)}
    hashes = {name:hashlib.sha256(data).hexdigest() for name,data in sounds.items()}
    manifest = Path(__file__).with_name('preset-demos.json')
    if args.update_hashes:
        manifest.write_text(json.dumps(hashes, indent=2)+'\n')
    if hashes != json.loads(manifest.read_text()):
        raise SystemExit('Unexpected demo audio. Review the recipe and hashes.')
    args.output.mkdir(exist_ok=True, parents=True)
    with (args.output/'DemoAudio.cpp').open('w') as cpp:
        cpp.write('#include "state/PresetBank.h"\nnamespace marbls::state {\n')
        for name,data in sounds.items():
            (args.output/(name+'.wav')).write_bytes(data)
            cpp.write(f'static constexpr char {name}[] =\n')
            for offset in range(0,len(data),96):
                cpp.write('"' + ''.join('\\x%02x' % x for x in data[offset:offset+96]) + '"\n')
            cpp.write(';\n')
        cpp.write('std::string_view demoAudio(Demo demo) noexcept {\n')
        for name in sounds:
            cpp.write(f'if (demo==Demo::{name.title()}) return {{{name},sizeof({name})-1}};\n')
        cpp.write('return {};\n}\n}\n')


if __name__ == '__main__':
    main()
