// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
namespace marbls::plugin {
using ParamId = std::uint32_t;
inline constexpr std::size_t parameterCount = 64;
static_assert(parameterCount<=64, "Parameter masks use 64 bits");
enum class ParameterId : ParamId {
    Rate=0x100, ClockRange=0x101, RhythmModel=0x102, RhythmBias=0x103,
    Jitter=0x104, DejaVu=0x105, LoopLength=0x106, RhythmMemory=0x107,
    XMemory=0x108, Spread=0x109, XBias=0x10a, Steps=0x10b, XRange=0x10c,
    Diversity=0x10d, Scale=0x10e, XClock=0x10f, TriggerSource=0x200,
    RestartMode=0x201, OutputDb=0x202, FadeInMs=0x203, FadeOutMs=0x204, Bypass=0x205
};
enum class LaneField : ParamId {
    Enabled=0x00, LevelDb=0x01, Pan=0x02, Position=0x03, PositionAmount=0x04,
    Transpose=0x05, PitchAmount=0x06, Length=0x07, LengthAmount=0x08,
    Direction=0x09, ReverseAmount=0x0a, Polyphony=0x0b, TriggerMode=0x0c, BeatInterval=0x0d
};
constexpr std::optional<ParamId> laneParameter(unsigned laneIndex, LaneField field) noexcept {
    if (laneIndex >= 3 || static_cast<ParamId>(field) > 0x0d) return {};
    return 0x300 + laneIndex * 0x20 + static_cast<ParamId>(field);
}
enum class ClockRange : std::uint8_t { Slow=0, Normal=1, Fast=2 };
enum class RhythmModel : std::uint8_t { CoinToss=0, Clusters=1, Drums=2, Independent=3, Divider=4, ThreeStates=5, Markov=6 };
enum class MemoryMode : std::uint8_t { Off=0, On=1, Locked=2 };
enum class XRange : std::uint8_t { ZeroToTwo=0, ZeroToFive=1, BipolarFive=2 };
enum class Diversity : std::uint8_t { Identical=0, Bump=1, Tilt=2 };
enum class Scale : std::uint8_t { Major=0, Minor=1, Pentatonic=2, Pelog=3, Bhairav=4, Shri=5 };
enum class XClock : std::uint8_t { Each=0, AllT1=1, AllT2=2, AllT3=3 };
enum class TriggerSource : std::uint8_t { Host=0, Midi=1 };
enum class RestartMode : std::uint8_t { Repeatable=0, Fresh=1 };
enum class Direction : std::uint8_t { Forward=0, Reverse=1 };
struct Parameter {
    ParamId id;
    std::string_view key, title, unit;
    double minimum, maximum, defaultValue;
    std::array<std::string_view, 12> choices{};
    std::array<double, 12> choiceValues{};
    std::uint8_t choiceCount = 0;
    bool bypass = false;
};
std::span<const Parameter> parameters() noexcept;
const Parameter* findParameter(ParamId) noexcept;
std::optional<std::size_t> parameterIndex(ParamId) noexcept;
std::optional<double> toNormalized(ParamId, double physical) noexcept;
std::optional<double> toPhysical(ParamId, double normalized) noexcept;
struct ParameterValues {
    // Canonical physical values: percentages are fractions; pan is [-1,1].
    std::array<double, parameterCount> values{};
    bool operator==(const ParameterValues&) const = default;
};
ParameterValues defaultParameters() noexcept;
bool validParameters(const ParameterValues&) noexcept;
bool setParameter(ParameterValues&, ParamId, double physical) noexcept;
}
