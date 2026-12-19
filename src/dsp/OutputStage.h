// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include "LinearRamp.h"
namespace marbls::dsp {
class OutputStage {
public:
    static constexpr double ceiling=0.8912509381337456;
    bool prepare(unsigned) noexcept;
    void advanceSilence(unsigned frames) noexcept {gain.advance(frames);}
    bool setGainDb(double db) noexcept;
    std::array<double,2> process64(std::array<double,2>) noexcept;
    std::array<float,2> process32(std::array<double,2>) noexcept;
    bool nonfiniteObserved() const noexcept{return nonfinite;}
    bool saturationObserved() const noexcept{return limited;}
private:
    LinearRamp gain{0.251188643150958,0.251188643150958,0.251188643150958};
    unsigned rampFrames{};
    bool nonfinite{},limited{};
};
}
