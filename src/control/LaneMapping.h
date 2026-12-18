// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "sample/SampleAsset.h"
#include <optional>
namespace marbls::control {
enum class EventSource : std::uint8_t { Host,Midi,Audition };
struct MappedEvent {
    sample::Generation generation;
    std::uint64_t begin{},end{},ordinal{},dueSample{};
    unsigned lane{},slice{},polyphony=8;
    double x{},u{},semitones{},velocity=1,fadeInMs=5,fadeOutMs=5,levelDb=0,pan=0;
    bool reverse{};
    EventSource source=EventSource::Host;
    bool operator==(const MappedEvent&) const=default;
};
// Compatibility entry used by initial playback fixtures; follows mapEvent.
std::optional<MappedEvent> mapDefaultEvent(const state::PatchState&,sample::Generation,
    unsigned lane,const std::array<double,3>& x,double velocity=1) noexcept;
struct AuditionEligibility {bool hostPlaying{};unsigned midiVoices{};};
std::optional<MappedEvent> mapEvent(const state::PatchState&,sample::Generation,unsigned lane,const std::array<double,3>& x,double velocity=1) noexcept;
std::optional<MappedEvent> auditionEvent(const state::PatchState&,sample::Generation,unsigned slice,AuditionEligibility) noexcept;
}
