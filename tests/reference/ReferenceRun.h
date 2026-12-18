// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ReferenceApi.h"
#include "TestHarness.h"
#include <array>
#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace marbls::reference {
inline constexpr Parameters cases[] = {
#include "ReferenceCases.inc"
};
inline constexpr int framesPerCase = 40960;
inline constexpr std::uint32_t seed = 42;
class Session {
    Api api;
    void* core;
public:
    explicit Session(Api value, std::uint32_t initial = seed) : api(value), core(api.create(initial)) {}
    ~Session() { api.destroy(core); }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    Output process(const Parameters& p, const Input& in) {
        Output out;
        api.process(core, p, in, out);
        return out;
    }
};
inline Input inputAt(int tick, int tPeriod = 200, int xPeriod = 275) {
    Input in;
    auto flags = [](int tick, int period) -> std::uint8_t {
        const bool high = tick % period < period / 2;
        const bool before = tick > 0 && (tick - 1) % period < period / 2;
        // stmlib HIGH=1, RISING=2, FALLING=4; initial input starts low.
        return (high ? 1 : 0) | (high && !before ? 2 : 0) | (!high && before ? 4 : 0);
    };
    for (int i = 0; i < 5; ++i) {
        in.t[i] = flags(tick + i, tPeriod); in.x[i] = flags(tick + i, xPeriod);
        in.ppq[i] = (tick + i) / 16000.; // 120 BPM at the native rate.
    }
    return in;
}
inline void finite(const Output& out) {
    for (auto& frame : out.volts) for (auto bits : frame) REQUIRE(std::isfinite(std::bit_cast<float>(bits)));
}
// Explicit little-endian, field-wise stream: five frames of X1/X2/X3/Y f32
// bits, t1/t2/t3 u8, note1/note2/note3 u8; 110 bytes/block, no ABI padding.
class Trace {
    std::ofstream stream;
public:
    Trace(const std::filesystem::path& directory, const std::string& name) {
        if (!directory.empty()) {
            std::filesystem::create_directories(directory);
            stream.open(directory / (name + ".bin"), std::ios::binary | std::ios::trunc);
            REQUIRE(stream.good());
        }
    }
    void append(const Output& out) {
        if (!stream.is_open()) return;
        for (int i = 0; i < 5; ++i) {
            for (int ch = 0; ch < 4; ++ch)
                for (int byte = 0; byte < 4; ++byte) stream.put(char(out.volts[i][ch] >> (8 * byte)));
            for (auto value : out.gates[i]) stream.put(char(value));
            for (auto value : out.noteGates[i]) stream.put(char(value));
        }
        REQUIRE(stream.good());
    }
};
inline void equal(const Output& expected, const Output& actual, int index, int tick) {
    if (expected != actual)
        throw std::runtime_error("raw output mismatch: case=" + std::to_string(index) +
                                 " native_tick=" + std::to_string(tick));
}
} // namespace marbls::reference
