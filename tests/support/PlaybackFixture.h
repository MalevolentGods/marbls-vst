// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "TestHarness.h"
#include "RealtimeGuards.h"
#include "dsp/VoicePool.h"
#include "dsp/OutputStage.h"
#include <cmath>
namespace marbls::test {
inline sample::SampleAsset constantAsset(unsigned channels=1,std::uint64_t frames=32000,unsigned rate=48000,float left=1,float right=-.5){
    sample::FloatPlanes pcm;pcm[0].resize(frames,left);if(channels==2)pcm[1].resize(frames,right);
    state::SampleIdentity id;id.rate=rate;id.frames=frames;id.layout=channels==1?state::Layout::Mono:state::Layout::LeftRight;
    return {id,{},std::move(pcm)};
}
inline state::PatchState defaultPatch(const sample::SampleAsset& asset){
    state::PatchState patch;patch.hasSample=true;patch.sample=asset.identity;patch.region={0,asset.identity.frames};
    REQUIRE(state::equalSlices(patch.sample,patch.region,16,patch.slices));return patch;
}
inline control::MappedEvent fullEvent(const sample::SampleAsset& asset,unsigned lane=1){
    control::MappedEvent event;event.generation={0,1};event.lane=lane;event.end=asset.identity.frames;return event;
}
inline double parameter(const plugin::ParameterValues& controls,plugin::ParameterId id){return controls.values[*plugin::parameterIndex(static_cast<plugin::ParamId>(id))];}
}
