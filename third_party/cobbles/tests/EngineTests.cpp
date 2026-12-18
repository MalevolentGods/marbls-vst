// SPDX-License-Identifier: AGPL-3.0-only
// Copyright 2026 Cobbles contributors.

#include "Sequencer.h"
#include "marbles/random/distributions.h"
#include <iostream>
#include <stdexcept>
#include <cstring>
#include <vector>
#include <tuple>
#include <random>
#include <chrono>
#define REQUIRE(x)                                                                                 \
    do {                                                                                           \
        if (!(x))                                                                                  \
            throw std::runtime_error(std::string(__func__) + ": " + #x + " line " +                \
                                     std::to_string(__LINE__));                                    \
    } while (false)
using namespace cobbles;
extern "C" void reference_init(unsigned, const void *);
extern "C" void reference_process(int, float, float, float, int, int, const stmlib::GateFlags *,
                                  const stmlib::GateFlags *, float *, bool *);
struct Event {
    int64_t sample;
    uint8_t status, a, b;
    bool operator==(const Event &) const = default;
};
struct Recorder {
    std::vector<Event> events;
    int64_t base = 0;
    MidiSink sink() {
        return {this, [](void *p, int offset, uint8_t s, uint8_t a, uint8_t b) {
                    auto &r = *static_cast<Recorder *>(p);
                    r.events.push_back({r.base + offset, s, a, b});
                }};
    }
};
void fidelity() {
    MarblesEngine engine;
    EngineParameters p;
    EngineInput input;
    EngineOutput result;
    EngineSnapshot snapshot;
    int compared = 0;
    for (int clock : {1, 2})
        for (int model = 0; model < 7; ++model)
            for (float deja : {0.f, .5f, 1.f}) {
                p.clock = clock;
                p.model = model;
                p.jitter = .3f;
                p.deja = deja;
                p.tDeja = p.xDeja = 1;
                engine.init(42);
                reference_init(42, preset_scales);
                stmlib::GateFlags tg = stmlib::GATE_FLAG_LOW, xg = stmlib::GATE_FLAG_LOW;
                for (int block = 0; block < 12800; ++block) {
                    for (int i = 0; i < 5; ++i) {
                        int tick = block * 5 + i;
                        tg = stmlib::ExtractGateFlags(tg, tick % 8000 < 4000);
                        xg = stmlib::ExtractGateFlags(xg, tick % 11000 < 5500);
                        input.t[i] = tg;
                        input.x[i] = xg;
                    }
                    float volts[20]{};
                    bool gates[15]{};
                    engine.process(p, input, result);
                    reference_process(model, 0, .3f, deja, clock == 2, 0, input.t, input.x, volts,
                                      gates);
                    REQUIRE(std::memcmp(result.volts, volts, sizeof(volts)) == 0);
                    REQUIRE(std::memcmp(result.gates, gates, sizeof(gates)) == 0);
                    ++compared;
                }
                engine.save(snapshot);
                REQUIRE(snapshot.size > 0);
                EngineOutput restored;
                engine.process(p, input, result);
                REQUIRE(engine.restore(snapshot));
                engine.process(p, input, restored);
                REQUIRE(std::memcmp(&result, &restored, sizeof(result)) == 0);
            }
    std::cout << "PASS upstream parity: " << compared
              << " native blocks, all models, internal/external clocks, Deja Vu 0/lock/shuffle; "
                 "snapshots "
              << snapshot.size << " bytes\n";
}
std::vector<Event> render(int block, double sr, Settings settings = {}, int seconds = 4) {
    Sequencer seq;
    seq.prepare(sr);
    Recorder recorder;
    for (int64_t base = 0; base < int64_t(sr * seconds); base += block) {
        recorder.base = base;
        seq.begin(settings, true, false, 0, recorder.sink());
        for (int i = 0; i < std::min<int64_t>(block, int64_t(sr * seconds) - base); ++i)
            seq.advance((base + i) * 2.0 / sr, 2.0 / sr, i, recorder.sink());
    }
    recorder.base = int64_t(sr * seconds);
    seq.begin(settings, false, false, 0, recorder.sink());
    return recorder.events;
}
void timing() {
    Settings s;
    s.notes[0] = s.notes[2] = true;
    s.ccEnabled[0] = s.ccEnabled[3] = true;
    s.engine.jitter = .4f;
    for (double sr : {44100., 48000., 96000.}) {
        const auto baseline = render(128, sr, s);
        REQUIRE(!baseline.empty());
        for (int block : {1, 7, 64, 257, 1024, 4096})
            REQUIRE(render(block, sr, s) == baseline);
        int balances[128]{};
        for (auto e : baseline) {
            if ((e.status & 0xf0) == 0x90)
                ++balances[e.a];
            if ((e.status & 0xf0) == 0x80)
                --balances[e.a];
            REQUIRE(balances[e.a] >= 0);
        }
        for (int n : balances)
            REQUIRE(n == 0);
    }
    std::cout << "PASS block partition invariance, 44.1/48/96 kHz, balanced notes, CC output\n";
    const auto reference = render(128, 48000, s);
    for (double sr : {44100., 96000.}) {
        const auto actual = render(257, sr, s);
        REQUIRE(actual.size() == reference.size());
        for (size_t i = 0; i < actual.size(); ++i) {
            REQUIRE(actual[i].status == reference[i].status && actual[i].a == reference[i].a &&
                    actual[i].b == reference[i].b);
            REQUIRE(std::abs(actual[i].sample / sr - reference[i].sample / 48000.) <
                    2. / 32000. + 2. / sr);
        }
    }
    // Repeated host loop wraps, including boundaries inside a host callback.
    Sequencer seq;
    seq.prepare(48000);
    Recorder r;
    Settings loopSettings;
    std::array<std::vector<Event>, 3> loops;
    for (int base = 0; base < 3 * 96000; base += 257) {
        r.base = base;
        seq.begin(loopSettings, true, false, 0, r.sink());
        for (int i = 0; i < std::min(257, 3 * 96000 - base); ++i)
            seq.advance(((base + i) % 96000) / 24000., 1. / 24000., i, r.sink());
    }
    for (auto e : r.events)
        if ((e.status & 0xf0) == 0x90) {
            const int loop = int(e.sample / 96000);
            e.sample %= 96000;
            loops[loop].push_back(e);
        }
    REQUIRE(!loops[0].empty());
    REQUIRE(loops[0] == loops[1]);
    REQUIRE(loops[0] == loops[2]);
    std::cout
        << "PASS cross-rate event identity/timing tolerance and repeatable in-buffer loop wraps\n";
}
void recallAndOverlap() {
    Sequencer seq;
    seq.prepare(48000);
    Settings s;
    s.notes[0] = s.notes[2] = true;
    s.engine.spread = 0;
    s.engine.xBias = .5f;
    s.engine.steps = 1;
    s.engine.xClock = 2;
    Recorder r;
    auto run = [&](unsigned actions) {
        seq.begin(s, true, true, actions, r.sink());
        for (int i = 0; i < 96000; ++i)
            seq.advance(i / 24000., 1. / 24000, i, r.sink());
        seq.begin(s, false, false, 0, r.sink());
    };
    run(0);
    const auto first = r.events;
    r.events.clear();
    run(0);
    REQUIRE(r.events == first);
    seq.begin(s, false, false, Capture, r.sink());
    SavedPatterns patterns;
    seq.save(patterns);
    REQUIRE(patterns.captured.size > 0);
    Sequencer other;
    other.prepare(48000);
    REQUIRE(other.load(patterns));
    int owners[128]{};
    for (auto e : first) {
        if ((e.status & 0xf0) == 0x90) {
            REQUIRE(owners[e.a] == 0);
            ++owners[e.a];
        }
        if ((e.status & 0xf0) == 0x80) {
            REQUIRE(owners[e.a] == 1);
            --owners[e.a];
        }
    }
    for (int x : owners)
        REQUIRE(x == 0);
    auto corrupt = patterns;
    corrupt.captured.bytes[0] ^=
        0xff; // RNG alone may be valid; truncated payload must never be accepted.
    corrupt.captured.size = 2;
    REQUIRE(!other.load(corrupt));
    s.fresh = true;
    s.engine.spread = .5f;
    s.engine.jitter = .3f;
    r.events.clear();
    run(0);
    auto a = r.events;
    r.events.clear();
    run(0);
    REQUIRE(r.events != a);
    std::cout << "PASS repeatable restart, pattern save/load, Fresh continuation, overlapping note "
                 "ownership, malformed snapshot rejection\n";
}
void learnAndSample() {
    Sequencer seq;
    seq.prepare(48000);
    Settings s;
    Recorder r;
    seq.begin(s, false, false, LearnStart, r.sink());
    for (int n : {60, 64, 67, 60, 60, 67}) {
        seq.midi(0x90, uint8_t(n), 100);
        seq.midi(0x80, uint8_t(n), 0);
    }
    seq.begin(s, false, false, LearnFinish, r.sink());
    REQUIRE(seq.learnStatus() == 2);
    REQUIRE(seq.learnCount() == 6);
    SavedPatterns saved;
    seq.save(saved);
    REQUIRE(saved.scales[0].num_degrees == 3);
    REQUIRE(saved.scales[0].degree[0].weight == 255);
    seq.begin(s, false, false, RestoreScale, r.sink());
    seq.save(saved);
    REQUIRE(saved.scales[0].num_degrees == 12);
    seq.begin(s, false, false, LearnStart, r.sink());
    seq.midi(0x90, 60, 100);
    seq.begin(s, false, false, LearnFinish, r.sink());
    REQUIRE(seq.learnStatus() == -1);
    s.engine.external = true;
    s.engine.xClock = 4;
    s.engine.spread = 0;
    s.engine.steps = .5f;
    s.notes[0] = s.notes[2] = true;
    seq.begin(s, true, false, Reset, r.sink());
    for (int i = 0; i < 144000; ++i) {
        if (i % 12000 == 0) {
            seq.midi(0x90, 37, 100);
            seq.midi(0x90, 72, 100);
        }
        if (i % 12000 == 6000)
            seq.midi(0x80, 37, 0);
        seq.advance(i / 24000., 1. / 24000, i, r.sink());
    }
    REQUIRE(std::any_of(r.events.begin(), r.events.end(),
                        [](auto e) { return (e.status & 0xf0) == 0x90 && e.a == 72; }));
    std::cout << "PASS weighted scale learning, rejected one-note scale, factory restore, "
                 "simultaneous external sample/clock\n";
}
void extremes() {
    REQUIRE(marbles::RandomStream::WordToFloat(UINT32_MAX) < 1.f);
    for (float u : {0.f, .05f, .95f, 1.f})
        for (float spread : {0.f, .5f, 1.f})
            for (float bias : {0.f, .5f, 1.f}) {
                REQUIRE(std::isfinite(marbles::BetaDistributionSample(u, spread, bias)));
                REQUIRE(std::isfinite(marbles::FastBetaDistributionSample(u)));
            }
    MarblesEngine engine;
    EngineParameters p;
    EngineInput input;
    EngineOutput out;
    std::mt19937 rng(21983);
    for (int k = 0; k < 120000; ++k) {
        if (k % 200 == 0) {
            p.model = int(rng() % 7);
            p.clock = int(rng() % 3);
            p.xClock = int(rng() % 5);
            p.xRange = int(rng() % 3);
            p.yRange = int(rng() % 3);
            p.diversity = int(rng() % 3);
            p.scale = int(rng() % 6);
            p.rate = float(int(rng() % 121) - 60);
            p.range = int(rng() % 3);
            p.bias = float(rng() % 3) * .5f;
            p.spread = float(rng() % 3) * .5f;
            p.xBias = float(rng() % 3) * .5f;
            p.jitter = float(rng() % 3) * .5f;
            p.widthRandom = float(rng() % 3) * .5f;
            p.steps = float(rng() % 3) * .5f;
            p.ySteps = float(rng() % 3) * .5f;
            p.external = rng() % 2;
            p.yDivision = int(rng() % 12);
        }
        for (int i = 0; i < 5; ++i) {
            input.ppq[i] = (k * 5 + i) * .0000625;
            input.t[i] = input.x[i] =
                (k * 5 + i) % 1000 < 500 ? stmlib::GATE_FLAG_HIGH : stmlib::GATE_FLAG_LOW;
        }
        input.sample = float(rng() % 3) * .5f;
        engine.process(p, input, out);
        for (auto &f : out.volts)
            for (float v : f)
                REQUIRE(std::isfinite(v));
    }
    std::cout << "PASS extreme control combinations and external sampling\n";
}
int main() {
    try {
        fidelity();
        timing();
        recallAndOverlap();
        learnAndSample();
        extremes();
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL " << e.what() << '\n';
        return 1;
    }
}
