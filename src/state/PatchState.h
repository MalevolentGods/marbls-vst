// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "plugin/Parameters.h"
#include "BeatState.h"
#include <array>
#include <cstdint>
#include <string_view>
namespace marbls::state {
using Digest = std::array<std::uint8_t, 32>;
template<std::size_t Capacity> struct Text {
    std::array<char, Capacity> bytes{};
    std::uint32_t size = 0;
    bool set(std::string_view value) noexcept {
        if (value.size() > Capacity) return false;
        for (std::size_t i = 0; i < value.size(); ++i) bytes[i] = value[i];
        size = static_cast<std::uint32_t>(value.size());
        return true;
    }
    std::string_view view() const noexcept { return {bytes.data(), size <= Capacity ? size : 0}; }
    bool operator==(const Text&) const = default;
};
enum class Layout : std::uint8_t { Mono = 1, LeftRight = 2 };
enum class Storage : std::uint8_t { Int32Pcm = 0, Float32Pcm = 1 };
struct SampleIdentity {
    std::uint32_t schema = 1;
    Digest audio{};
    std::uint32_t rate = 0;
    std::uint64_t frames = 0;
    Layout layout = Layout::Mono;
    bool operator==(const SampleIdentity&) const = default;
};
struct SourceProvenance {
    Digest originalFile{};
    std::uint64_t originalBytes = 0;
    Text<128> container, codec, decoder;
    Text<64> osBuild;
    std::uint32_t bits = 0, originalChannels = 0;
    std::array<std::uint32_t, 2> selectedChannels{};
    std::uint64_t priming = 0, remainder = 0, rawFrames = 0, validStart = 0, validFrames = 0, sanitized = 0;
    bool operator==(const SourceProvenance&) const = default;
};
enum class ReferenceKind : std::uint8_t { None = 0, ExternalFile = 1, ProjectRelative = 2, PortablePayload = 3, FactoryDemo = 4 };
struct MediaReference {
    ReferenceKind kind = ReferenceKind::None;
    Text<4096> location, rootHint;
    Digest referencedFile{}; // Distinct from retained original source bytes.
    std::uint64_t referencedBytes=0; // Zero means unknown in an earlier schema-1 chunk.
    SampleIdentity playable;
    Storage storage = Storage::Float32Pcm;
    std::uint64_t payloadOffset = 0, payloadBytes = 0;
    bool operator==(const MediaReference&) const = default;
};
struct Region { std::uint64_t start = 0, end = 0; bool operator==(const Region&) const = default; };
struct SliceMap {
    std::uint32_t requested = 16, count = 0;
    std::array<std::uint64_t, 65> boundaries{};
    std::uint64_t revision = 0;
    bool operator==(const SliceMap&) const = default;
};
struct GeneratorArchive {
    std::uint32_t version = 1, size = 0;
    std::array<std::uint8_t, 32768> bytes{};
    bool operator==(const GeneratorArchive&) const = default;
};
struct DelayedControlFrame {
    std::uint64_t dueSample = 0, nativeTick = 0, ordinal = 0;
    std::array<float, 4> volts{};
    std::array<bool, 3> gates{};
    bool operator==(const DelayedControlFrame&) const = default;
};
struct ClockBridgeState {
    std::uint64_t nativeTick = 0, hostSample = 0, nextOrdinal = 0;
    std::array<std::uint8_t, 5> t{}, x{};
    std::array<double, 5> ppq{};
    std::uint32_t partialCount = 0, delayHead = 0, delayCount = 0, latency = 0;
    std::array<bool, 3> previousGates{};
    std::array<DelayedControlFrame, 32> delayed{};
    std::array<double, plugin::parameterCount> automationEndpoints{};
    double hostRate = 48000, tempo = 120, lastPpq = 0;
    bool contextValid = false;
    bool operator==(const ClockBridgeState&) const = default;
};
struct WorkingPattern {
    GeneratorArchive engine, initialRestart;
    ClockBridgeState bridge;
    BeatState beat;
    BeatSeeds initialBeat{1,2,3};
    std::uint64_t seedSequence = 1, actionOrdinal = 0, completedRevision = 0;
    std::uint32_t latestSeed = 1;
    bool operator==(const WorkingPattern&) const = default;
};
struct CapturedPattern {
    bool present = false;
    SampleIdentity sample;
    Region region;
    SliceMap slices;
    plugin::ParameterValues controls;
    GeneratorArchive restart;
    BeatSeeds beatRestart{1,2,3};
    std::uint64_t seedSequence = 1, actionOrdinal = 0, revision = 0;
    std::uint32_t latestSeed = 1, factoryScales = 1;
    bool operator==(const CapturedPattern&) const = default;
};
enum class IntentKind : std::uint8_t { Parameter=0, Install=1, Reset=2, NewPattern=3, Capture=4, Audition=5, Region=6, Slices=7, CaptureComplete=8, Cancelled=9 };
struct PendingIntent {
    std::uint64_t revision=0;
    IntentKind kind=IntentKind::Parameter;
    plugin::ParamId parameter=0;
    double value=0;
    std::uint32_t seed=0;
    // Full targets/scalars are already represented in the saved mirror. Capture
    // is a future boundary action, never falsely represented as completed audio.
    bool folded=true;
    bool operator==(const PendingIntent&) const = default;
};
// Only a pending boundary capture needs a historical prefix. Later ordinary
// edits are replayed in revision order. At most two full targets may follow it,
// matching the immutable-target capacity; New Pattern engines are staged again
// from their recorded seed outside processing.
struct ReplayTarget {
    std::uint64_t revision=0,seedSequence=1,actionOrdinal=0;
    std::uint32_t latestSeed=1;
    Region region;
    SliceMap slices;
    plugin::ParameterValues controls;
    CapturedPattern captured;
    bool operator==(const ReplayTarget&) const = default;
};
struct CaptureReplay {
    std::uint64_t revision=0;
    SampleIdentity sample;
    Region region;
    SliceMap slices;
    plugin::ParameterValues controls;
    WorkingPattern working;
    std::uint32_t targetCount=0;
    std::array<ReplayTarget,2> targets{};
    bool operator==(const CaptureReplay&) const = default;
};
struct PatchState {
    std::uint32_t schema = 1, algorithm = 1, factoryScales = 1;
    bool hasSample = false;
    SampleIdentity sample;
    SourceProvenance provenance;
    MediaReference media;
    Text<256> presetName;
    Region region;
    SliceMap slices;
    plugin::ParameterValues controls = plugin::defaultParameters();
    WorkingPattern working;
    CapturedPattern captured;
    std::uint64_t acceptedRevision = 0, completedRevision = 0;
    // Reset has a reserved safety handoff outside the 32 ordinary entries.
    // Superseded entries are cancelled, never represented as applied audio.
    std::uint64_t supersededRevision=0,pendingResetRevision=0;
    std::uint32_t pendingIntentCount=0;
    std::array<PendingIntent,32> pendingIntents{};
    CaptureReplay replay;
    bool operator==(const PatchState&) const = default;
};
// Value-shape validation only; byte archive/UTF-8/content validation is T011/T012.
bool validSample(const SampleIdentity&) noexcept;
bool validGeometry(const SampleIdentity&, const Region&, const SliceMap&) noexcept;
bool validPatchValues(const PatchState&) noexcept;
bool equalSlices(const SampleIdentity&, const Region&, std::uint32_t requested, SliceMap&) noexcept;
}
