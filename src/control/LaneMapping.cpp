// SPDX-License-Identifier: AGPL-3.0-only
#include "LaneMapping.h"
#include <algorithm>
#include <cmath>
namespace marbls::control {
std::optional<MappedEvent> mapEvent(const state::PatchState& patch,sample::Generation generation,unsigned lane,const std::array<double,3>& x,double velocity) noexcept{
    if(lane>=3 || !generation || !patch.hasSample || !state::validGeometry(patch.sample,patch.region,patch.slices) ||
       !plugin::validParameters(patch.controls) || !std::isfinite(velocity) || velocity<0 || velocity>1)return {};
    const double v=x[lane];if(!std::isfinite(v))return {};
    auto parameter=[&](plugin::ParamId id){return patch.controls.values[*plugin::parameterIndex(id)];};
    auto value=[&](plugin::LaneField field){return parameter(*plugin::laneParameter(lane,field));};
    if(value(plugin::LaneField::Enabled)==0)return {};
    const auto range=static_cast<plugin::XRange>(static_cast<unsigned>(parameter(static_cast<plugin::ParamId>(plugin::ParameterId::XRange))));
    const double low=range==plugin::XRange::BipolarFive?-5:0,high=range==plugin::XRange::ZeroToTwo?2:5;
    MappedEvent event;event.generation=generation;event.lane=lane;event.polyphony=static_cast<unsigned>(value(plugin::LaneField::Polyphony));event.velocity=velocity;event.x=v;
    event.u=std::clamp((v-low)/(high-low),0.,1.);
    const auto position=std::clamp(value(plugin::LaneField::Position)+value(plugin::LaneField::PositionAmount)*(event.u-.5),0.,1.);
    event.slice=std::min(patch.slices.count-1,static_cast<unsigned>(std::floor(position*patch.slices.count)));
    const auto pitchAmount=value(plugin::LaneField::PitchAmount);
    event.semitones=std::clamp(value(plugin::LaneField::Transpose)+(pitchAmount==0?0:12*v*pitchAmount),-24.,24.);
    const auto fraction=std::clamp(value(plugin::LaneField::Length)*(1-value(plugin::LaneField::LengthAmount)*event.u),.01,1.);
    const auto reverseAmount=value(plugin::LaneField::ReverseAmount);
    event.reverse=(value(plugin::LaneField::Direction)!=0) != (reverseAmount>0 && event.u>=1-reverseAmount);
    const auto a=patch.slices.boundaries[event.slice],b=patch.slices.boundaries[event.slice+1];
    const auto extent=std::max<std::uint64_t>(1,std::min<std::uint64_t>(b-a,static_cast<std::uint64_t>(std::floor((b-a)*fraction))));
    event.begin=event.reverse?b-extent:a;event.end=event.reverse?b:a+extent;
    event.levelDb=value(plugin::LaneField::LevelDb);event.pan=value(plugin::LaneField::Pan);
    event.fadeInMs=parameter(static_cast<plugin::ParamId>(plugin::ParameterId::FadeInMs));
    event.fadeOutMs=parameter(static_cast<plugin::ParamId>(plugin::ParameterId::FadeOutMs));return event;
}
std::optional<MappedEvent> auditionEvent(const state::PatchState& patch,sample::Generation generation,unsigned slice,AuditionEligibility eligibility) noexcept{
    if(eligibility.hostPlaying || eligibility.midiVoices || !generation || !patch.hasSample ||
       !state::validGeometry(patch.sample,patch.region,patch.slices) || slice>=patch.slices.count || !plugin::validParameters(patch.controls))return {};
    auto parameter=[&](plugin::ParamId id){return patch.controls.values[*plugin::parameterIndex(id)];};
    auto lane=[&](plugin::LaneField field){return parameter(*plugin::laneParameter(1,field));};
    MappedEvent event;event.source=EventSource::Audition;event.generation=generation;event.lane=1;event.slice=slice;event.polyphony=static_cast<unsigned>(lane(plugin::LaneField::Polyphony));
    event.begin=patch.slices.boundaries[slice];
    event.end=event.begin+std::max<std::uint64_t>(1,static_cast<std::uint64_t>(std::floor((patch.slices.boundaries[slice+1]-event.begin)*lane(plugin::LaneField::Length))));
    event.semitones=lane(plugin::LaneField::Transpose);event.levelDb=lane(plugin::LaneField::LevelDb);event.pan=lane(plugin::LaneField::Pan);
    event.fadeInMs=parameter(static_cast<plugin::ParamId>(plugin::ParameterId::FadeInMs));
    event.fadeOutMs=parameter(static_cast<plugin::ParamId>(plugin::ParameterId::FadeOutMs));return event;
}
std::optional<MappedEvent> mapDefaultEvent(const state::PatchState& patch,sample::Generation generation,unsigned lane,
    const std::array<double,3>& x,double velocity) noexcept {
    return mapEvent(patch,generation,lane,x,velocity);
}
}
