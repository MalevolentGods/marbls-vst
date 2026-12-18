// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "sample/SamplePreview.h"
#include "dsp/Playhead.h"
namespace marbls::plugin {
struct EditorTelemetry {
    std::uint64_t sequence{},overloads{},completedRevision{};
    ParameterValues controls=defaultParameters();
    sample::Generation generation;
    state::Region region;
    state::SliceMap slices;
    std::array<dsp::Playhead,24> playheads{};
    unsigned playheadCount{},midiVoices{};
    unsigned clockBacklog{};
    std::uint64_t maximumClockLateness{}; // Host samples, excluding fixed latency.
    unsigned hostRate=48000;
    std::uint64_t timingLost{},timingInvalid{},deadlineMisses{};
    bool outputLimited{},nonFiniteOutput{};
    bool playing{},suspended{},fault{},unsupportedContext{};
};
}
