// SPDX-License-Identifier: AGPL-3.0-only
// Control/scale wiring adapted from Cobbles tests/Reference.cpp (2026 contributors).
// All generator algorithms below this adapter are pristine MIT upstream sources.
#include "ReferenceApi.h"
#include "marbles/random/x_y_generator.h"
#include "FactoryScales.h"
#include <array>
#include <bit>
#include <cstddef>
#include <memory>

namespace marbls::reference {
namespace {
struct Core {
    marbles::RandomGenerator random;
    marbles::RandomStream stream;
    marbles::TGenerator t;
    marbles::XYGenerator xy;
    bool gates[3][2]{}, notes[3][2]{};
};
struct Storage {
    alignas(Core) std::array<std::byte, sizeof(Core)> bytes{};
    Core* value;
    explicit Storage(std::uint32_t seed) : value(::new (bytes.data()) Core) {
        value->random.Init(seed);
        value->stream.Init(&value->random);
        value->t.Init(&value->stream, 32000);
        value->xy.Init(&value->stream, 32000);
        for (int slot = 0; slot < 6; ++slot)
            for (int channel = 0; channel < 4; ++channel)
                value->xy.LoadScale(channel, slot, cobbles::preset_scales[slot]);
    }
    ~Storage() { std::destroy_at(value); }
};
void process(void* pointer, const Parameters& p, const Input& in, Output& out) {
    auto& core = *static_cast<Storage*>(pointer)->value;
    float external[5]{}, master[5]{}, a[5]{}, b[5]{};
    bool gates[10]{}, raw[5][3]{};
    marbles::Ramps ramps{external, master, {a, b}};
    auto deja = [](int mode, float amount) { return mode == 2 ? .5f : mode == 1 ? amount : 0.f; };
    core.t.set_model(marbles::TGeneratorModel(p.model));
    core.t.set_range(marbles::TGeneratorRange(p.range));
    core.t.set_rate(p.rate); core.t.set_bias(p.bias); core.t.set_jitter(p.jitter);
    core.t.set_pulse_width_mean(p.width); core.t.set_pulse_width_std(p.widthRandom);
    core.t.set_length(p.length); core.t.set_deja_vu(deja(p.tDeja, p.deja));
    // Pristine firmware has no PPQ host path. Callers exclude clock=0 parity.
    core.t.Process(p.clock == 2, in.t, ramps, gates, 5);
    for (int i = 0; i < 5; ++i) {
        raw[i][0] = gates[2 * i]; raw[i][1] = master[i] < .5f; raw[i][2] = gates[2 * i + 1];
    }
    const int divisors[] = {64, 48, 32, 24, 16, 12, 8, 6, 4, 3, 2, 1};
    marbles::GroupSettings x{marbles::ControlMode(p.diversity), marbles::VoltageRange(p.xRange),
        p.external, in.sample, p.spread, p.xBias, p.steps, deja(p.xDeja, p.deja),
        p.scale, p.length, {1, 1}};
    marbles::GroupSettings y{marbles::CONTROL_MODE_IDENTICAL, marbles::VoltageRange(p.yRange),
        false, 0, p.ySpread, p.yBias, p.ySteps, 0, p.scale, 1, {1, divisors[p.yDivision]}};
    float volts[20]{};
    core.xy.Process(marbles::ClockSource(p.xClock), x, y, in.x, ramps, volts, 5);
    for (int i = 0; i < 5; ++i) {
        for (int ch = 0; ch < 4; ++ch) out.volts[i][ch] = std::bit_cast<std::uint32_t>(volts[i * 4 + ch]);
        for (int ch = 0; ch < 3; ++ch) {
            out.gates[i][ch] = core.gates[ch][0];
            core.gates[ch][0] = core.gates[ch][1]; core.gates[ch][1] = raw[i][ch];
            out.noteGates[i][ch] = core.notes[ch][0];
            core.notes[ch][0] = core.notes[ch][1];
            core.notes[ch][1] = p.xClock == 4 ? bool(in.x[i] & 1) : raw[i][p.xClock == 0 ? ch : p.xClock - 1];
        }
    }
}
} // namespace
#ifndef MARBLS_REFERENCE_FUNCTION
#define MARBLS_REFERENCE_FUNCTION pristine
#endif
Api MARBLS_REFERENCE_FUNCTION() {
    return {[](std::uint32_t seed) -> void* { return new Storage(seed); },
            [](void* core) { delete static_cast<Storage*>(core); }, process};
}
} // namespace marbls::reference
