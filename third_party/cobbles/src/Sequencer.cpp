// SPDX-License-Identifier: AGPL-3.0-only
// Copyright 2026 Cobbles contributors.

#include "Sequencer.h"
#include <algorithm>

namespace cobbles {
Sequencer::Sequencer() {
    std::copy(std::begin(preset_scales), std::end(preset_scales), scales);
    recorder.Init();
    engine.save(captured);
}
void Sequencer::prepare(double sr) {
    sampleRate = std::clamp(sr, 8000.0, 384000.0);
    latencySamples = int(std::ceil(5.0 * sampleRate / engineRate));
    active = false;
    hostSample = 0;
    engineTick = 0;
    fill = read = write = queued = 0;
    // Preserve ownership until the next callback can emit note-offs. A host
    // can re-prepare after a device/rate change without a stopped callback.
    preparedNeedsFlush = true;
    std::fill(std::begin(previousGates), std::end(previousGates), false);
    tGate = xGate = stmlib::GATE_FLAG_LOW;
    tHigh = xHigh = false;
    havePpq = false;
}
void Sequencer::noteOff(int lane, int offset, MidiSink sink) {
    const int note = activeNotes[lane];
    if (note >= 0 && --owners[note] == 0)
        sink.emit(offset, 0x80 | (previousSettings.channel - 1), note, 0);
    activeNotes[lane] = -1;
}
void Sequencer::flush(int offset, MidiSink sink) {
    for (int lane = 0; lane < 6; ++lane)
        noteOff(lane, offset, sink);
    std::fill(std::begin(previousGates), std::end(previousGates), false);
    lastCC.fill(-1);
    ccCountdown = 0;
}
void Sequencer::restart(int offset, MidiSink sink, bool restore) {
    flush(offset, sink);
    if (restore) {
        engine.restore(captured);
        for (int i = 0; i < 6; ++i)
            engine.loadScale(i, scales[i]);
    }
    engine.invalidateHostPhase();
    hostSample = 0;
    engineTick = 0;
    fill = read = write = queued = 0;
    havePpq = false;
    tGate = xGate = stmlib::GATE_FLAG_LOW;
}
void Sequencer::begin(const Settings &next, bool playing, bool discontinuity, unsigned actions,
                      MidiSink sink) {
    if (preparedNeedsFlush) {
        flush(0, sink);
        preparedNeedsFlush = false;
    }
    const bool routingChanged =
        next.channel != settings.channel || next.root != settings.root ||
        next.engine.xClock != settings.engine.xClock ||
        !std::equal(std::begin(next.notes), std::end(next.notes), settings.notes) ||
        !std::equal(std::begin(next.drums), std::end(next.drums), settings.drums) ||
        !std::equal(std::begin(next.drumNote), std::end(next.drumNote), settings.drumNote);
    const bool reseed = next.seed != settings.seed;
    if (routingChanged || (actions & Panic))
        flush(0, sink);
    if (!std::equal(std::begin(next.cc), std::end(next.cc), settings.cc) ||
        !std::equal(std::begin(next.ccEnabled), std::end(next.ccEnabled), settings.ccEnabled))
        lastCC.fill(-1);
    settings = next;
    if (reseed) {
        engine.init(settings.seed);
        for (int i = 0; i < 6; ++i)
            engine.loadScale(i, scales[i]);
        engine.save(captured);
    }
    const bool running = (playing || settings.preview) && !settings.bypass;
    if (reseed || (actions & Reset) || (running && (!active || discontinuity)))
        restart(0, sink, !settings.fresh || reseed || (actions & Reset));
    if (!running && active) {
        flush(0, sink);
        fill = read = write = queued = 0;
        tHigh = xHigh = false;
    }
    active = running;
    previousSettings = settings;
    if (actions & LearnStart) {
        recorder.Clear();
        learning = true;
        learnedNotes = 0;
        learningResult = 1;
    }
    if (actions & LearnFinish) {
        marbles::Scale scale{};
        if (learning && recorder.ExtractScale(&scale) && MarblesEngine::validScale(scale)) {
            scales[settings.engine.scale] = scale;
            engine.loadScale(settings.engine.scale, scale);
            learningResult = 2;
        } else
            learningResult = -1;
        learning = false;
    }
    if (actions & RestoreScale) {
        scales[settings.engine.scale] = preset_scales[settings.engine.scale];
        engine.loadScale(settings.engine.scale, scales[settings.engine.scale]);
        learningResult = 0;
    }
    if (actions & Capture)
        capturePending = true;
    if (!active && capturePending) {
        engine.save(captured);
        capturePending = false;
    }
}
void Sequencer::midi(uint8_t status, uint8_t a, uint8_t b) {
    const auto type = status & 0xf0;
    const bool on = type == 0x90 && b > 0;
    const bool off = type == 0x80 || (type == 0x90 && b == 0);
    if (on || off) {
        if (a == settings.tClockNote)
            tHigh = on;
        if (a == settings.xClockNote)
            xHigh = on;
        if (on) {
            sampleNote = std::clamp(.5f + (int(a) - settings.root) / 120.f, 0.f, 1.f);
            if (learning) {
                recorder.NewNote(float(int(a) - settings.root) / 12.f);
                recorder.AcceptNote();
                ++learnedNotes;
            }
        }
    }
    if (type == 0xb0 && a == settings.inputCC)
        sampleCC = b / 127.f;
    if (type == 0xb0 && (a == 120 || a == 123))
        tHigh = xHigh = false;
}
void Sequencer::advance(double ppq, double beatsPerSample, int offset, MidiSink sink) {
    if (!active)
        return;
    if (havePpq && ppq < lastPpq - 2 * beatsPerSample)
        restart(offset, sink, !settings.fresh);
    lastPpq = ppq;
    havePpq = true;
    while (double(hostSample) + 1e-8 >= double(engineTick) * sampleRate / engineRate) {
        const double exactTime = double(engineTick) * sampleRate / engineRate;
        input.ppq[fill] = ppq + (exactTime - double(hostSample)) * beatsPerSample;
        tGate = stmlib::ExtractGateFlags(tGate, tHigh);
        xGate = stmlib::ExtractGateFlags(xGate, xHigh);
        input.t[fill] = tGate;
        input.x[fill] = xGate;
        input.sample = settings.sampleSource == 0 ? sampleNote : sampleCC;
        tickSamples[fill] = hostSample;
        ++engineTick;
        if (++fill == 5) {
            engine.process(settings.engine, input, result);
            for (int i = 0; i < 5; ++i) {
                auto &f = queue[write];
                std::copy(std::begin(result.volts[i]), std::end(result.volts[i]), f.volts);
                std::copy(std::begin(result.gates[i]), std::end(result.gates[i]), f.gates);
                std::copy(std::begin(result.noteGates[i]), std::end(result.noteGates[i]), f.notes);
                f.due = tickSamples[i] + latencySamples;
                write = (write + 1) % int(queue.size());
                ++queued;
            }
            fill = 0;
            if (capturePending) {
                engine.save(captured);
                capturePending = false;
            }
        }
    }
    while (queued > 0 && queue[read].due <= hostSample) {
        frame(read, offset, sink);
        read = (read + 1) % int(queue.size());
        --queued;
    }
    ++hostSample;
}
void Sequencer::frame(int index, int offset, MidiSink sink) {
    const auto &f = queue[index];
    for (int lane = 0; lane < 6; ++lane) {
        const int ch = lane % 3;
        const bool enabled = lane < 3 ? settings.notes[ch] : settings.drums[ch];
        const bool gate = enabled && (lane < 3 ? f.notes[ch] : f.gates[ch]);
        if (!gate && previousGates[lane])
            noteOff(lane, offset, sink);
        if (gate && !previousGates[lane]) {
            const int note =
                lane < 3 ? std::clamp(int(std::lround(settings.root + f.volts[ch] * 12.f)), 0, 127)
                         : settings.drumNote[ch];
            activeNotes[lane] = note;
            if (owners[note]++ == 0) {
                sink.emit(offset, 0x90 | (settings.channel - 1), note, settings.velocity);
                ++notesSent;
            }
        }
        previousGates[lane] = gate;
    }
    if (ccCountdown-- <= 0) {
        ccCountdown = 159;
        for (int ch = 0; ch < 4; ++ch)
            if (settings.ccEnabled[ch]) {
                int range = ch == 3 ? settings.engine.yRange : settings.engine.xRange;
                float scale = range == 0 ? 2.f : range == 1 ? 5.f : 10.f;
                float bias = range == 2 ? 5.f : 0.f;
                const int value =
                    std::clamp(int(std::lround((f.volts[ch] + bias) / scale * 127.f)), 0, 127);
                // A duplicate assignment has one owner (the first enabled output).
                bool duplicate = false;
                for (int earlier = 0; earlier < ch; ++earlier)
                    duplicate |=
                        settings.ccEnabled[earlier] && settings.cc[earlier] == settings.cc[ch];
                if (!duplicate && value != lastCC[ch]) {
                    sink.emit(offset, 0xb0 | (settings.channel - 1), settings.cc[ch], value);
                    lastCC[ch] = value;
                }
            }
    }
}
void Sequencer::save(SavedPatterns &state) {
    state.seed = settings.seed;
    state.captured = captured;
    engine.save(state.continuation);
    std::copy(std::begin(scales), std::end(scales), state.scales);
}
bool Sequencer::load(SavedPatterns &state) {
    for (const auto &s : state.scales)
        if (!MarblesEngine::validScale(s))
            return false;
    if (!engine.restore(state.captured) || !engine.restore(state.continuation))
        return false;
    captured = state.captured;
    settings.seed = state.seed;
    std::copy(std::begin(state.scales), std::end(state.scales), scales);
    active = false;
    fill = read = write = queued = 0;
    learning = false;
    return true;
}
} // namespace cobbles
