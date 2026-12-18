// SPDX-License-Identifier: AGPL-3.0-only
// Copyright 2026 Cobbles contributors.

#include "MarblesEngine.h"
#include <algorithm>
#include <memory>

namespace cobbles {
void MarblesEngine::init(uint32_t seed) {
    random.reset();
    stream.reset();
    t.reset();
    xy.reset();
    random.get().Init(seed);
    stream.get().Init(&random.get());
    t.get().Init(&stream.get(), float(engineRate));
    xy.get().Init(&stream.get(), float(engineRate));
    for (int i = 0; i < 6; ++i)
        loadScale(i, preset_scales[i]);
    for (auto &a : gateTail)
        std::fill(std::begin(a), std::end(a), false);
    for (auto &a : noteTail)
        std::fill(std::begin(a), std::end(a), false);
}
bool MarblesEngine::validScale(const marbles::Scale &s) {
    if (!std::isfinite(s.base_interval) || s.base_interval <= 0 || s.base_interval > 10 ||
        s.num_degrees < 1 || s.num_degrees > 16)
        return false;
    bool root = false;
    for (int i = 0; i < s.num_degrees; ++i) {
        if (!std::isfinite(s.degree[i].voltage) || s.degree[i].voltage < -.1f ||
            s.degree[i].voltage >= s.base_interval ||
            (i && s.degree[i].voltage < s.degree[i - 1].voltage))
            return false;
        root |= s.degree[i].weight == 255;
    }
    return root;
}
void MarblesEngine::loadScale(int slot, const marbles::Scale &scale) {
    if (slot < 0 || slot >= 6 || !validScale(scale))
        return;
    // Also initialize Y's quantizers: firmware leaves them with an empty mask
    // above level zero, which is unsafe when Y STEPS is turned clockwise.
    for (int channel = 0; channel < 4; ++channel)
        xy.get().LoadScale(channel, slot, scale);
}
void MarblesEngine::process(const EngineParameters &p, const EngineInput &input,
                            EngineOutput &out) {
    float master[5]{}, external[5]{}, slave1[5]{}, slave3[5]{};
    marbles::Ramps ramps{external, master, {slave1, slave3}};
    bool gates[10]{};
    auto deja = [](int mode, float amount) { return mode == 2 ? .5f : mode == 1 ? amount : 0.f; };
    t.get().set_model(marbles::TGeneratorModel(p.model));
    t.get().set_range(marbles::TGeneratorRange(p.range));
    t.get().set_rate(p.rate);
    t.get().set_bias(p.bias);
    t.get().set_jitter(p.jitter);
    t.get().set_pulse_width_mean(p.width);
    t.get().set_pulse_width_std(p.widthRandom);
    t.get().set_length(p.length);
    t.get().set_deja_vu(deja(p.tDeja, p.deja));
    bool reset = false;
    t.get().Process(p.clock != 1, &reset, input.t, ramps, gates, 5,
                    p.clock == 0 ? input.ppq : nullptr);
    const int divisors[] = {64, 48, 32, 24, 16, 12, 8, 6, 4, 3, 2, 1};
    marbles::GroupSettings x{marbles::ControlMode(p.diversity),
                             marbles::VoltageRange(p.xRange),
                             p.external,
                             input.sample,
                             p.spread,
                             p.xBias,
                             p.steps,
                             deja(p.xDeja, p.deja),
                             p.scale,
                             p.length,
                             {1, 1}};
    marbles::GroupSettings y{marbles::CONTROL_MODE_IDENTICAL,
                             marbles::VoltageRange(p.yRange),
                             false,
                             0,
                             p.ySpread,
                             p.yBias,
                             p.ySteps,
                             0,
                             p.scale,
                             1,
                             {1, divisors[p.yDivision]}};
    // Preserve gates before XYGenerator reuses the ramp workspaces.
    bool raw[5][3]{};
    for (int i = 0; i < 5; ++i) {
        raw[i][0] = gates[2 * i];
        raw[i][1] = master[i] < .5f;
        raw[i][2] = gates[2 * i + 1];
    }
    reset = false;
    xy.get().Process(marbles::ClockSource(p.xClock), x, y, &reset, input.x, ramps, &out.volts[0][0],
                     5);
    for (int i = 0; i < 5; ++i)
        for (int ch = 0; ch < 3; ++ch) {
            const bool ng = p.xClock == 4 ? bool(input.x[i] & stmlib::GATE_FLAG_HIGH)
                                          : raw[i][p.xClock == 0 ? ch : p.xClock - 1];
            out.gates[i][ch] = gateTail[ch][0];
            gateTail[ch][0] = gateTail[ch][1];
            gateTail[ch][1] = raw[i][ch];
            out.noteGates[i][ch] = noteTail[ch][0];
            noteTail[ch][0] = noteTail[ch][1];
            noteTail[ch][1] = ng;
        }
}
void MarblesEngine::save(EngineSnapshot &state) {
    StateArchive<false> a{state.bytes};
    a(random.get(), t.get(), xy.get(), gateTail, noteTail);
    state.size = a.ok ? uint32_t(a.position) : 0;
}
bool MarblesEngine::restore(EngineSnapshot &state) {
    if (state.size > state.bytes.size() || state.size == 0)
        return false;
    StateArchive<true> a{std::span(state.bytes.data(), state.size)};
    a(random.get(), t.get(), xy.get(), gateTail, noteTail);
    if (!a.ok || a.position != state.size) {
        init(1);
        return false;
    }
    return true;
}
} // namespace cobbles
