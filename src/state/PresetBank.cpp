// SPDX-License-Identifier: AGPL-3.0-only
#include "PresetBank.h"
#include <algorithm>
#include <stdexcept>

namespace marbls::state {
std::optional<Demo> findDemo(std::string_view location) noexcept {
    for(unsigned i=0;i<demoLocations.size();++i)
        if(location==demoLocations[i])return Demo(i);
    return {};
}

namespace {
using namespace plugin;
using P=ParameterId;
using F=LaneField;
using Edits=std::initializer_list<std::pair<P,double>>;
using LaneEdits=std::initializer_list<std::pair<F,double>>;

FactoryPreset sound(std::string_view name, Demo demo, unsigned slices, Edits generator,
                    LaneEdits left, LaneEdits centre, LaneEdits right) {
    FactoryPreset result{name,{demo,slices}};
    auto set=[&](ParamId id,double value){
        if(!setParameter(result.settings.controls,id,value))throw std::logic_error("Invalid factory control");
    };
    for(auto [key,value]:generator)set(ParamId(key),value);
    unsigned lane=0;
    for(auto fields:{left,centre,right}){
        set(*laneParameter(lane,F::Enabled),fields.size()?1:0);
        for(auto [key,value]:fields)set(*laneParameter(lane,key),value);
        ++lane;
    }
    return result;
}
}
std::span<const FactoryPreset> factoryPresets(){
    // Each row starts from the public defaults. Empty lanes are disabled.
    static const std::array bank{
        sound("Aurora",Demo::Chord,2,
            {{P::ClockRange,0},{P::RhythmModel,4},{P::Spread,.23},{P::Steps,.15},{P::FadeInMs,96},{P::FadeOutMs,100}},
            {{F::LevelDb,-10},{F::Pan,-.72},{F::Transpose,-12},{F::TriggerMode,1},{F::BeatInterval,4}},
            {{F::LevelDb,-5},{F::TriggerMode,1},{F::BeatInterval,2}},
            {{F::LevelDb,-9},{F::Pan,.72},{F::Direction,1},{F::Transpose,12},{F::TriggerMode,2}}),
        sound("Undertow",Demo::Voice,4,
            {{P::Rate,-8},{P::RhythmModel,5},{P::Diversity,2},{P::FadeInMs,65},{P::FadeOutMs,90},{P::Scale,1}},
            {{F::LevelDb,-10},{F::Pan,-.45},{F::Direction,1},{F::PitchAmount,.12}},
            {{F::LevelDb,-7},{F::TriggerMode,1},{F::BeatInterval,2},{F::Transpose,-12}},
            {{F::LevelDb,-12},{F::Pan,.52},{F::Direction,1},{F::LengthAmount,.45}}),
        sound("Glass Garden",Demo::Pluck,8,
            {{P::Rate,7},{P::RhythmModel,0},{P::Scale,2},{P::Steps,1},{P::XRange,0},{P::Spread,.68},{P::Diversity,1}},
            {{F::LevelDb,-4},{F::Pan,-.6},{F::PitchAmount,1}},
            {{F::LevelDb,-6},{F::Transpose,-12},{F::TriggerMode,1},{F::BeatInterval,2}},
            {{F::LevelDb,-5},{F::Pan,.6},{F::PitchAmount,1},{F::Length,.66}}),
        sound("Afterimage",Demo::Chord,6,
            {{P::Rate,2},{P::RhythmModel,6},{P::XMemory,2},{P::LoopLength,5},{P::XClock,2},{P::Steps,1},{P::Scale,1},{P::Spread,.21},{P::FadeInMs,45},{P::FadeOutMs,75}},
            {{F::LevelDb,-6},{F::PitchAmount,.5},{F::Pan,-.35},{F::ReverseAmount,.45}},
            {{F::LevelDb,-4},{F::PitchAmount,.5},{F::Transpose,-12},{F::Pan,.35}},{}),
        sound("Pendulum",Demo::Pluck,8,
            {{P::RhythmModel,4},{P::XRange,0},{P::XMemory,1},{P::DejaVu,.44},{P::Scale,0},{P::Steps,.94},{P::LoopLength,7}},
            {{F::LevelDb,-4},{F::Pan,-.64},{F::TriggerMode,1},{F::BeatInterval,.5},{F::PitchAmount,1},{F::Transpose,-12}},
            {},{{F::LevelDb,-5},{F::Pan,.64},{F::TriggerMode,1},{F::BeatInterval,1},{F::Direction,1},{F::PitchAmount,1}}),
        sound("Ghost Choir",Demo::Voice,8,
            {{P::RhythmModel,3},{P::Scale,5},{P::Spread,.25},{P::Steps,.9},{P::FadeInMs,24},{P::FadeOutMs,60},{P::Diversity,2}},
            {{F::LevelDb,-9},{F::Pan,-.78},{F::PitchAmount,.55},{F::TriggerMode,2}},
            {{F::LevelDb,-8},{F::TriggerMode,1},{F::BeatInterval,1},{F::Transpose,-5}},
            {{F::LevelDb,-9},{F::Pan,.78},{F::Transpose,7},{F::ReverseAmount,.6},{F::TriggerMode,2}}),
        sound("Loose Change",Demo::Drums,16,
            {{P::RhythmModel,2},{P::Rate,12},{P::RhythmMemory,2},{P::LoopLength,8},{P::Jitter,.04},{P::FadeInMs,1},{P::Diversity,1}},
            {{F::LevelDb,-3},{F::Position,0},{F::PositionAmount,.15},{F::Transpose,-3}},
            {{F::LevelDb,0},{F::Length,.85}},
            {{F::LevelDb,-4},{F::Position,.75},{F::PositionAmount,.4},{F::Pan,.33},{F::Length,.35}}),
        sound("Sidewinder",Demo::Pluck,12,
            {{P::Rate,13},{P::RhythmModel,6},{P::RhythmMemory,1},{P::XMemory,1},{P::DejaVu,.68},{P::LoopLength,7},{P::Steps,1},{P::Scale,3},{P::XRange,0},{P::Diversity,2}},
            {{F::LevelDb,-3},{F::Pan,-.35},{F::PitchAmount,1},{F::LengthAmount,.85}},
            {{F::LevelDb,-1},{F::Transpose,-12},{F::PitchAmount,1},{F::LengthAmount,.72},{F::Pan,.35}},{}),
        sound("Switchback",Demo::Drums,16,
            {{P::Rate,14},{P::RhythmModel,5},{P::Spread,.62},{P::FadeInMs,1},{P::FadeOutMs,9}},
            {{F::LevelDb,-2},{F::Direction,1},{F::Pan,-.25},{F::Length,.72}},
            {{F::LevelDb,0},{F::TriggerMode,1},{F::BeatInterval,.5}},
            {{F::LevelDb,-2},{F::Direction,1},{F::Transpose,-7},{F::ReverseAmount,.35},{F::Pan,.25}}),
        sound("Stammer",Demo::Voice,24,
            {{P::ClockRange,2},{P::Rate,9},{P::RhythmModel,1},{P::RhythmBias,.71},{P::XMemory,2},{P::LoopLength,3},{P::Spread,.16},{P::FadeInMs,2}},
            {{F::LevelDb,-7},{F::Length,.43},{F::Polyphony,1},{F::Pan,-.33}},
            {{F::LevelDb,-7},{F::Length,.62},{F::LengthAmount,.7},{F::PitchAmount,.22}},
            {{F::LevelDb,-8},{F::Length,.32},{F::Transpose,12},{F::Pan,.33}}),
        sound("Fault Line",Demo::Drums,32,
            {{P::ClockRange,2},{P::Rate,6},{P::RhythmModel,3},{P::Jitter,.44},{P::Spread,.56},{P::Scale,4},{P::Steps,.92},{P::Diversity,2},{P::FadeInMs,1}},
            {{F::LevelDb,-4},{F::PitchAmount,.7},{F::Pan,-.72},{F::Polyphony,2}},
            {{F::LevelDb,-4},{F::Transpose,-9},{F::ReverseAmount,.25}},
            {{F::LevelDb,-4},{F::PitchAmount,1},{F::Pan,.72},{F::LengthAmount,.73}}),
        sound("Meltdown",Demo::Drums,64,
            {{P::ClockRange,2},{P::Rate,24},{P::RhythmModel,1},{P::RhythmBias,.79},{P::Jitter,.31},{P::Spread,.87},{P::Diversity,1},{P::FadeInMs,1},{P::FadeOutMs,3}},
            {{F::LevelDb,-4},{F::Pan,-.8},{F::PitchAmount,.6},{F::ReverseAmount,.56},{F::LengthAmount,.64}},
            {{F::LevelDb,-2},{F::Transpose,-12},{F::TriggerMode,1},{F::BeatInterval,.125},{F::LengthAmount,.4}},
            {{F::LevelDb,-4},{F::Pan,.8},{F::Transpose,7},{F::PitchAmount,.42},{F::ReverseAmount,.84}})
    };
    return bank;
}
}
