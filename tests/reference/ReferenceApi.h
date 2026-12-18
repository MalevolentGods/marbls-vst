// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>

namespace marbls::reference {
// Host/framework-independent ABI across three independently compiled cores.
struct Parameters {
    int clock = 0, model = 0, range = 1, length = 8, tDeja = 0, xDeja = 0;
    float rate = 0, bias = .5f, jitter = 0, width = .5f, widthRandom = 0, deja = .5f;
    int xRange = 2, diversity = 0, scale = 0, xClock = 0;
    float spread = .5f, xBias = .5f, steps = .65f;
    bool external = false;
    int yRange = 2, yDivision = 4;
    float ySpread = .5f, yBias = .5f, ySteps = 0;
};
struct Input {
    std::uint8_t t[5]{}, x[5]{};
    double ppq[5]{};
    float sample = .5f;
};
struct Output {
    std::uint32_t volts[5][4]{};
    std::uint8_t gates[5][3]{}, noteGates[5][3]{};
    bool operator==(const Output&) const = default;
};
struct Api {
    void* (*create)(std::uint32_t seed);
    void (*destroy)(void*);
    void (*process)(void*, const Parameters&, const Input&, Output&);
};
Api production();
Api pristine();
Api endpointDiagnostic(); // Pristine plus the inherited lag endpoint fix; never the pristine oracle.
Api candidate();
} // namespace marbls::reference
