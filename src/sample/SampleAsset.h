// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "state/PatchState.h"
#include <array>
#include <variant>
#include <vector>
namespace marbls::sample {
struct Generation {
    std::uint8_t slot = 0;
    std::uint64_t epoch = 0;
    bool operator==(const Generation&) const = default;
    explicit operator bool() const noexcept { return slot<2 && epoch>0; }
};
using IntegerPlanes = std::array<std::vector<std::int32_t>,2>;
using FloatPlanes = std::array<std::vector<float>,2>;
using Pcm = std::variant<IntegerPlanes,FloatPlanes>;
struct WavePoint { float minimum=0, maximum=0; };
// Construct off audio, then publish only as const SampleAsset. No writable source descriptor.
struct SampleAsset {
    const state::SampleIdentity identity;
    const state::SourceProvenance provenance;
    const Pcm pcm;
    const std::vector<WavePoint> waveform;
    const std::uint32_t warnings;
    SampleAsset(state::SampleIdentity s, state::SourceProvenance p, Pcm data,
                std::vector<WavePoint> wave={}, std::uint32_t warningBits=0)
        : identity(s), provenance(p), pcm(std::move(data)), waveform(std::move(wave)), warnings(warningBits) {}
    bool valid() const noexcept;
    std::uint64_t allocatedBytes() const noexcept;
};
}
