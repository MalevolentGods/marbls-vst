// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>
#include <optional>
namespace marbls::state {
struct PatternSeed {std::uint64_t sequence{},ordinal{};std::uint32_t seed{};bool operator==(const PatternSeed&) const=default;};
// Persisted private action sequence, independent of Marbles' working RNG.
std::optional<PatternSeed> nextPatternSeed(PatternSeed) noexcept;
}
