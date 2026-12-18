// SPDX-License-Identifier: AGPL-3.0-only
// Copyright 2026 Cobbles contributors.

#include "marbles/random/x_y_generator.h"
#include <array>
#include <cstddef>
#include <new>
// Compiled with marbles renamed to reference_marbles. These source files are
// pristine upstream copies, independent of the adapter's vendored implementation.
struct ReferenceCore {
    marbles::RandomGenerator random;
    marbles::RandomStream stream;
    marbles::TGenerator t;
    marbles::XYGenerator xy;
    bool tails[3][2]{};
};
alignas(ReferenceCore) static std::byte storage[sizeof(ReferenceCore)];
static ReferenceCore *core = nullptr;
extern "C" void reference_init(unsigned seed, const void *scales) {
    if (core)
        core->~ReferenceCore();
    std::fill(std::begin(storage), std::end(storage), std::byte{});
    core = new (storage) ReferenceCore;
    core->random.Init(seed);
    core->stream.Init(&core->random);
    core->t.Init(&core->stream, 32000);
    core->xy.Init(&core->stream, 32000);
    const auto *table = static_cast<const marbles::Scale *>(scales);
    for (int i = 0; i < 6; ++i)
        for (int ch = 0; ch < 4; ++ch)
            core->xy.LoadScale(ch, i, table[i]);
}
extern "C" void reference_process(int model, float rate, float jitter, float deja, int clock,
                                  int xclock, const stmlib::GateFlags *tc,
                                  const stmlib::GateFlags *xc, float *voltages, bool *outGates) {
    float external[5]{}, master[5]{}, a[5]{}, b[5]{};
    bool gates[10]{};
    marbles::Ramps ramps{external, master, {a, b}};
    core->t.set_model(marbles::TGeneratorModel(model));
    core->t.set_range(marbles::T_GENERATOR_RANGE_1X);
    core->t.set_rate(rate);
    core->t.set_jitter(jitter);
    core->t.set_bias(.5f);
    core->t.set_pulse_width_mean(.5f);
    core->t.set_pulse_width_std(0);
    core->t.set_deja_vu(deja);
    core->t.set_length(8);
    core->t.Process(clock, tc, ramps, gates, 5);
    for (int i = 0; i < 5; ++i)
        for (int ch = 0; ch < 3; ++ch) {
            outGates[i * 3 + ch] = core->tails[ch][0];
            core->tails[ch][0] = core->tails[ch][1];
            core->tails[ch][1] = ch == 1 ? master[i] < .5f : gates[2 * i + (ch == 2)];
        }
    marbles::GroupSettings x{marbles::CONTROL_MODE_IDENTICAL,
                             marbles::VOLTAGE_RANGE_FULL,
                             false,
                             .5f,
                             .5f,
                             .5f,
                             .65f,
                             deja,
                             0,
                             8,
                             {1, 1}};
    marbles::GroupSettings y{marbles::CONTROL_MODE_IDENTICAL,
                             marbles::VOLTAGE_RANGE_FULL,
                             false,
                             0,
                             .5f,
                             .5f,
                             0,
                             0,
                             0,
                             1,
                             {1, 16}};
    core->xy.Process(marbles::ClockSource(xclock), x, y, xc, ramps, voltages, 5);
}
