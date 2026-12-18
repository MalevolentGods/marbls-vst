// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "sample/SampleAsset.h"
namespace marbls::dsp {
struct ReadSpan {
    double step{};
    std::uint64_t outputFrames{};
    unsigned taps{};
};
// Prepared on event admission; borrows an immutable asset held by its voice.
// Every output index is evaluated from n * step, independently of call order.
class SincReader {
public:
    bool prepare(const sample::SampleAsset&,std::uint64_t begin,std::uint64_t end,
                 bool reverse,unsigned hostRate,double semitones) noexcept;
    ReadSpan span() const noexcept {return plan;}
    std::array<double,2> read(std::uint64_t outputIndex) const noexcept;
    // Four consecutive dry samples. Indices past the end yield silence.
    using Frames=std::array<std::array<double,2>,4>;
    Frames readFour(std::uint64_t outputIndex) const noexcept;
private:
    ReadSpan plan;
    std::array<const void*,2> channels{};
    std::uint64_t begin{},end{};
    unsigned channelCount{};
    bool integer{},reverse{};
};
}
