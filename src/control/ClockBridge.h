// SPDX-License-Identifier: AGPL-3.0-only
// Bridge timing adapted from Cobbles Sequencer (Copyright 2026 Cobbles contributors).
#pragma once
#include "MarblesEngine.h"
#include "state/PatchState.h"
#include <span>
namespace marbls::control {
struct HostControlSample {
    double ppq{}, beatsPerSample{};
    EngineParameters parameters{}; // Validated physical values at the completion boundary.
    bool midi{};
};
struct ControlDelivery {
    state::DelayedControlFrame frame;
    std::array<bool,3> rising{};
    std::uint8_t midiMask{};
    std::array<float,3> velocity{};
    bool operator==(const ControlDelivery&) const = default;
};
struct ControlSink {
    void* context{};
    void (*deliver)(void*,const ControlDelivery&) noexcept{};
};
// Fixed internal values, created only by a live/validated engine. Not a wire format.
struct BridgeContinuation {
    RuntimeEngineState engine;
    state::ClockBridgeState clock;
};
class ClockBridge {
public:
    static constexpr unsigned midiCapacity=960;
    bool enqueueMidi(std::uint8_t,const std::array<float,3>&) noexcept;
    unsigned pendingMidi() const noexcept { return midiCount_; }
    std::uint64_t maximumMidiLateness() const noexcept { return midiLateness_; }
    bool prepare(std::uint32_t hostRate,std::uint32_t seed) noexcept; // Non-processing.
    bool reconfigure(std::uint32_t hostRate) noexcept; // Retain working/restart engines; discard timing.
    bool setRestart(const RuntimeEngineState&) noexcept; // Already validated off audio.
    bool resetWorking(const RuntimeEngineState&) noexcept;
    void start(bool repeatable = true) noexcept;
    void stop() noexcept;
    bool advance(const HostControlSample&,ControlSink = {}) noexcept;
    bool process(std::span<const HostControlSample>,ControlSink = {}) noexcept;
    void saveEngine(state::GeneratorArchive&) noexcept; // Non-processing archive / reference tests.
    void captureWorking(RuntimeEngineState& target) noexcept { engine_.captureRuntime(target); }
    const RuntimeEngineState& restart() const noexcept { return initial_; }
    bool captureRestart() noexcept {
        engine_.captureRuntime(initial_);
        return initial_.ready();
    }
    void capture(BridgeContinuation&) noexcept; // Sole owner copies to an owned slot.
    static bool validSavedClock(const state::ClockBridgeState&) noexcept;
    bool resume(const BridgeContinuation&) noexcept; // Non-processing validated staging.
    const state::ClockBridgeState& clock() const noexcept { return clock_; } // Sole owner only.
    bool faulted() const noexcept { return faulted_; }
    std::uint32_t latency() const noexcept { return clock_.latency; }
private:
    void clearTiming() noexcept;
    MarblesEngine engine_;
    RuntimeEngineState initial_;
    state::ClockBridgeState clock_;
    struct MidiGroup {std::uint64_t tick{};std::uint8_t mask{};std::array<float,3> velocity{};};
    std::array<MidiGroup,midiCapacity> midi_{};
    unsigned midiHead_{},midiCount_{},midiClocked_{};
    std::uint64_t midiLateness_{};
    bool prepared_{}, faulted_{};
};
}
