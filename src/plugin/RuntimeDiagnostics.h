// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace marbls::plugin {
struct Timebase { std::uint32_t numerator{}, denominator{}; };
Timebase systemTimebase() noexcept; // Preparation thread only.
std::uint64_t monotonicTicks() noexcept;
enum class EntryKind : std::uint8_t { Process, SetProcessing };
struct TimingToken {
    std::uint64_t ordinal{}, start{};
    std::uint32_t frames{}, rate{};
    EntryKind kind{};
};
struct TimingSample {
    std::uint64_t ordinal{}, ticks{};
    std::uint32_t frames{}, rate{};
    EntryKind kind{};
    bool valid{};
};
struct TimingStats {
    std::uint64_t begun{}, completed{}, lost{}, invalid{}, maximum{};
    std::array<std::uint64_t, 65> histogram{}; // bit_width(ticks), including zero
};
// Strict exact rational comparison. No rounded microseconds enter this decision.
bool belowQuarterDeadline(std::uint64_t ticks, Timebase, std::uint32_t frames,
                          std::uint32_t rate) noexcept;
class RuntimeDiagnostics {
public:
    static constexpr std::size_t capacity = 4096;
    explicit RuntimeDiagnostics(Timebase clock) noexcept : clock_(clock) {}
    TimingToken begin(std::uint64_t tick, std::uint32_t frames, std::uint32_t rate,
                      EntryKind kind = EntryKind::Process) noexcept;
    void end(TimingToken, std::uint64_t tick) noexcept;
    bool drain(TimingSample&) noexcept; // Single off-audio consumer.
    TimingStats stats() const noexcept; // Acceptance requires producer quiescence.
    Timebase timebase() const noexcept { return clock_; }
private:
    Timebase clock_;
    std::array<TimingSample, capacity> samples_{};
    std::atomic<std::uint64_t> written_{}, read_{};
    std::atomic<std::uint64_t> begun_{}, completed_{}, lost_{}, invalid_{}, maximum_{};
    std::array<std::atomic<std::uint64_t>, 65> histogram_{};
    std::uint64_t active_{}; // Sole processing owner, never read by the consumer.
};
// Off-audio accumulator verifies every record plus independent producer counts.
class TimingAssessment {
public:
    explicit TimingAssessment(Timebase clock) noexcept : clock_(clock) {}
    void observe(const TimingSample&) noexcept;
    bool complete(const TimingStats&) const noexcept;
    bool samplesComplete(const TimingStats&) const noexcept;
    std::uint64_t observedSamples() const noexcept { return count_; }
    std::uint64_t deadlineFailures() const noexcept { return deadlineFailures_; }
    std::uint64_t measuredCallbacks() const noexcept { return callbacks_; }
private:
    Timebase clock_;
    std::uint64_t count_{}, callbacks_{}, maximum_{}, deadlineFailures_{};
    std::array<std::uint64_t, 65> histogram_{};
    bool valid_{true};
};
} // namespace marbls::plugin
