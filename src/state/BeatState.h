// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstdint>
namespace marbls::state {
using BeatSeeds=std::array<std::uint32_t,3>;
struct BeatLaneState {
    double nextPpq=0,interval=1;
    std::uint8_t mode=0;
    bool armed=false;
    bool operator==(const BeatLaneState&) const=default;
};
struct BeatState {
    BeatSeeds random{1,2,3};
    std::array<BeatLaneState,3> lanes{};
    std::array<double,3> latestX{};
    // One lane mask per output sample, covering the existing maximum latency.
    std::array<std::uint8_t,32> pending{};
    std::uint32_t head=0;
    double expectedPpq=0;
    bool running=false;
    bool operator==(const BeatState&) const=default;
};
}
