// SPDX-License-Identifier: AGPL-3.0-only
// Copyright 2026 Cobbles contributors.

#pragma once
#include "MarblesEngine.h"
#include "marbles/scale_recorder.h"

namespace cobbles {
struct Settings {
    EngineParameters engine;
    bool notes[3]{false, true, false}, drums[3]{}, ccEnabled[4]{};
    int drumNote[3]{36, 38, 42}, cc[4]{20, 21, 22, 23};
    int root = 60, velocity = 100, channel = 1, tClockNote = 36, xClockNote = 37, inputCC = 20,
        sampleSource = 0;
    bool fresh = false, preview = false, bypass = false;
    uint32_t seed = 1;
};
struct MidiSink {
    void *context = nullptr;
    void (*send)(void *, int, uint8_t, uint8_t, uint8_t) = nullptr;
    void emit(int offset, uint8_t status, int a, int b) const {
        if (send)
            send(context, offset, status, uint8_t(a), uint8_t(b));
    }
};
struct SavedPatterns {
    uint64_t generation = 0;
    uint32_t seed = 1;
    EngineSnapshot captured, continuation;
    marbles::Scale scales[6]{};
};
enum Action : unsigned {
    Capture = 1,
    Reset = 2,
    Panic = 4,
    LearnStart = 8,
    LearnFinish = 16,
    RestoreScale = 32
};

class Sequencer {
  public:
    Sequencer();
    void prepare(double sampleRate);
    void begin(const Settings &, bool playing, bool discontinuity, unsigned actions, MidiSink);
    // MIDI input is consumed before advance() at the same host offset.
    void midi(uint8_t status, uint8_t a, uint8_t b);
    void advance(double ppq, double beatsPerSample, int offset, MidiSink);
    void flush(int offset, MidiSink);
    void save(SavedPatterns &);
    bool load(SavedPatterns &);
    int latency() const {
        return latencySamples;
    }
    const EngineOutput &output() const {
        return result;
    }
    int learnCount() const {
        return learnedNotes;
    }
    int learnStatus() const {
        return learningResult;
    } // 0 idle, 1 learning, 2 accepted, -1 insufficient
    uint64_t noteCount() const {
        return notesSent;
    }

  private:
    void restart(int offset, MidiSink, bool restore);
    void frame(int i, int offset, MidiSink);
    void noteOff(int lane, int offset, MidiSink);
    MarblesEngine engine;
    EngineSnapshot captured;
    marbles::Scale scales[6]{};
    marbles::ScaleRecorder recorder;
    Settings settings, previousSettings;
    EngineInput input;
    EngineOutput result;
    struct ScheduledFrame {
        float volts[4];
        bool gates[3], notes[3];
        int64_t due;
    };
    std::array<ScheduledFrame, 32> queue{};
    int read = 0, write = 0, queued = 0;
    std::array<int64_t, 5> tickSamples{};
    std::array<int, 6> activeNotes{-1, -1, -1, -1, -1, -1};
    std::array<int, 128> owners{};
    std::array<int, 4> lastCC{-1, -1, -1, -1};
    bool previousGates[6]{};
    stmlib::GateFlags tGate = stmlib::GATE_FLAG_LOW, xGate = stmlib::GATE_FLAG_LOW;
    bool tHigh = false, xHigh = false, active = false, learning = false, capturePending = false;
    float sampleNote = .5f, sampleCC = .5f;
    int fill = 0, latencySamples = 8, ccCountdown = 0, learnedNotes = 0, learningResult = 0;
    int64_t hostSample = 0;
    uint64_t engineTick = 0, notesSent = 0;
    double sampleRate = 48000, lastPpq = 0;
    bool havePpq = false, preparedNeedsFlush = false;
};
} // namespace cobbles
