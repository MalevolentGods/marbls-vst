// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "dsp/VoicePool.h"
namespace marbls::plugin {
// Optional qualification sink. Register only while processing is stopped. A sink
// runs inside the audited callback and must use preallocated, bounded storage.
struct EventObservation {
    control::MappedEvent event;
    std::uint64_t renderedFrame{};
    dsp::VoiceAdmission admission{};
    bool operator==(const EventObservation&) const=default;
};
struct EventObserver {void* context{};void (*observe)(void*,const EventObservation&) noexcept{};};
}
