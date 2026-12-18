// SPDX-License-Identifier: AGPL-3.0-only
// Test boundary for the adapted candidate, compiled independently of both oracles.
#include "ReferenceApi.h"
#include "control/MarblesEngine.h"
#include <bit>
namespace marbls::reference {
Api candidate() {
    return {
        [](std::uint32_t seed) -> void* {
            auto* core = new marbls::control::MarblesEngine;
            core->init(seed);
            return core;
        },
        [](void* core) { delete static_cast<marbls::control::MarblesEngine*>(core); },
        [](void* core, const Parameters& source, const Input& in, Output& out) {
            marbls::control::EngineParameters p;
#define COPY(field) p.field = source.field
            COPY(clock); COPY(model); COPY(range); COPY(length); COPY(tDeja); COPY(xDeja);
            COPY(rate); COPY(bias); COPY(jitter); COPY(width); COPY(widthRandom); COPY(deja);
            COPY(xRange); COPY(diversity); COPY(scale); COPY(xClock); COPY(spread); COPY(xBias);
            COPY(steps); COPY(external); COPY(yRange); COPY(yDivision); COPY(ySpread); COPY(yBias); COPY(ySteps);
#undef COPY
            marbls::control::EngineInput input;
            input.sample = in.sample;
            for (int i = 0; i < 5; ++i) {
                input.t[i] = in.t[i]; input.x[i] = in.x[i]; input.ppq[i] = in.ppq[i];
            }
            marbls::control::EngineOutput result;
            static_cast<marbls::control::MarblesEngine*>(core)->process(p, input, result);
            for (int i = 0; i < 5; ++i) {
                for (int ch = 0; ch < 4; ++ch) out.volts[i][ch] = std::bit_cast<std::uint32_t>(result.volts[i][ch]);
                for (int ch = 0; ch < 3; ++ch) {
                    out.gates[i][ch] = result.gates[i][ch];
                    out.noteGates[i][ch] = result.noteGates[i][ch];
                }
            }
        }};
}
} // namespace marbls::reference
