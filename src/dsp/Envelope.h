// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>
namespace marbls::dsp {
struct Envelope {
    double attack{},release{};std::uint64_t frames{};
    bool prepare(std::uint64_t outputFrames,unsigned rate,double fadeInMs,double fadeOutMs) noexcept;
    double value(std::uint64_t frame) const noexcept;
};
}
