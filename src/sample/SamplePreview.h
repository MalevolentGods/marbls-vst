// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "SampleAsset.h"
namespace marbls::sample {
enum class MediaAvailability : std::uint8_t { Empty,Playable,Missing,Changed };
// Bounded display copy, never a lease on PCM or an audio-thread UI reference.
struct SamplePreview {
    std::uint64_t request{};
    // Persists across subsequent save/relink/import requests until the next
    // complete state restoration. Controllers must not depend on job status.
    std::uint64_t restoredRequest{};
    Generation generation;
    state::SampleIdentity identity;
    state::SourceProvenance provenance;
    state::Text<4096> path;
    state::Text<256> presetName;
    state::ReferenceKind reference=state::ReferenceKind::ExternalFile;
    bool libraryReference=false;
    MediaAvailability availability=MediaAvailability::Empty;
    std::array<WavePoint,2048> points{};
    std::uint64_t framesPerPoint=256;
    unsigned pointCount{},warnings{};
};
}
