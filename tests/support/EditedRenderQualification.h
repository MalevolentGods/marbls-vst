// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PlaybackFixture.h"
#include "control/ClockBridge.h"
#include <bit>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <numbers>
namespace marbls::test {
struct EditedDecision {
    control::MappedEvent event;dsp::VoiceAdmission admission{};std::uint64_t frame{};
    bool operator==(const EditedDecision&) const=default;
};
struct EditedTrace {
    std::vector<std::array<double,2>> audio;
    std::vector<EditedDecision> decisions;
    state::GeneratorArchive engine;
    std::uint64_t drops{};
};
inline EditedTrace editedTimeline(unsigned rate,unsigned partition){
    sample::FloatPlanes pcm;pcm[0].resize(48000);pcm[1].resize(48000);
    for(unsigned i=0;i<48000;++i){pcm[0][i]=float(.4*std::sin(2*std::numbers::pi*220*i/48000)+.1*std::sin(2*std::numbers::pi*777*i/48000));pcm[1][i]=float(.3*std::sin(2*std::numbers::pi*330*i/48000));}
    state::SampleIdentity identity;identity.rate=48000;identity.frames=48000;identity.layout=state::Layout::LeftRight;
    sample::SampleAsset asset(identity,{},std::move(pcm));auto patch=defaultPatch(asset);REQUIRE(state::equalSlices(identity,patch.region,8,patch.slices));
    auto laneValue=[&](unsigned lane,plugin::LaneField field,double value){return plugin::setParameter(patch.controls,*plugin::laneParameter(lane,field),value);};
    for(unsigned lane=0;lane<3;++lane){REQUIRE(laneValue(lane,plugin::LaneField::Enabled,1));REQUIRE(laneValue(lane,plugin::LaneField::Transpose,lane==0?-12:lane==1?7.37:12));
        REQUIRE(laneValue(lane,plugin::LaneField::PitchAmount,.1));REQUIRE(laneValue(lane,plugin::LaneField::ReverseAmount,.5));REQUIRE(laneValue(lane,plugin::LaneField::Length,.75));
        REQUIRE(laneValue(lane,plugin::LaneField::LengthAmount,.25));REQUIRE(laneValue(lane,plugin::LaneField::LevelDb,-3.*lane));REQUIRE(laneValue(lane,plugin::LaneField::Pan,double(lane)-1));}
    control::ClockBridge bridge;REQUIRE(bridge.prepare(rate,42));bridge.start();dsp::VoicePool voices;dsp::OutputStage output;REQUIRE(output.prepare(rate));
    EditedTrace result;result.audio.resize(rate);result.decisions.reserve(4096);
    struct Context {state::PatchState& patch;sample::SampleAsset& asset;dsp::VoicePool& voices;EditedTrace& result;unsigned rate,frame{};bool valid=true;} context{patch,asset,voices,result,rate};
    control::ControlSink sink{&context,[](void* p,const control::ControlDelivery& delivery) noexcept{
        auto& c=*static_cast<Context*>(p);std::array<double,3> x{};for(unsigned lane=0;lane<3;++lane)x[lane]=delivery.frame.volts[lane];
        for(unsigned lane=0;lane<3;++lane)if(delivery.rising[lane])if(auto event=control::mapEvent(c.patch,{0,1},lane,x)){
            event->ordinal=delivery.frame.ordinal;event->dueSample=delivery.frame.dueSample;
            if(c.result.decisions.size()==c.result.decisions.capacity()){c.valid=false;return;}
            auto admission=c.voices.start(c.asset,*event,c.rate);c.valid&=admission!=dsp::VoiceAdmission::Invalid && delivery.frame.dueSample==c.frame;
            c.result.decisions.push_back({*event,admission,c.frame});
        }
    }};
    control::EngineParameters engine;engine.rate=36;engine.model=3;engine.spread=1;engine.xRange=2;engine.tDeja=1;engine.xDeja=1;engine.deja=.5;
    unsigned at=0,random=19;bool okay=true;resetGuards();
    {RealtimeScope guard;while(at<rate){random=random*1664525u+1013904223u;auto count=std::min(partition?partition:1+random%1024,rate-at);okay&=bridge.process({},sink);
        for(unsigned n=0;n<count;++n,++at){
            if(at==rate/5){patch.region={100,47000};okay&=state::equalSlices(identity,patch.region,16,patch.slices);}
            if(at==rate/3){okay&=laneValue(0,plugin::LaneField::Enabled,0);voices.releaseLane(0,1);}
            if(at==rate/2){okay&=laneValue(0,plugin::LaneField::Enabled,1);for(unsigned lane=0;lane<3;++lane){auto level=lane==0?-12:lane==1?-6:-3;auto pan=1.-lane;okay&=laneValue(lane,plugin::LaneField::LevelDb,level);okay&=laneValue(lane,plugin::LaneField::Pan,pan);okay&=voices.setLaneGainPan(lane,level,pan);}}
            if(at==2*rate/3)okay&=output.setGainDb(-1);
            if(at==3*rate/4)for(unsigned lane=0;lane<3;++lane){okay&=laneValue(lane,plugin::LaneField::PitchAmount,.8);okay&=laneValue(lane,plugin::LaneField::ReverseAmount,1);}
            context.frame=at;control::HostControlSample input;input.ppq=at*2./rate;input.beatsPerSample=2./rate;input.parameters=engine;
            okay&=bridge.advance(input,sink);result.audio[at]=output.process64(voices.render());
        }
    }bridge.saveEngine(result.engine);result.drops=voices.overloads();}
    REQUIRE(okay && context.valid && guardCounts().clean());return result;
}
inline void editedQualification(const std::filesystem::path& directory){
    if(!directory.empty())std::filesystem::create_directories(directory);
    for(unsigned rate:{44100,48000,88200,96000,176400,192000}){
        auto expected=editedTimeline(rate,64);REQUIRE(!expected.decisions.empty());double peak=0,energy=0,maxError=0;
        for(auto frame:expected.audio)for(auto value:frame){REQUIRE(std::isfinite(value) && std::abs(value)<=dsp::OutputStage::ceiling);peak=std::max(peak,std::abs(value));energy+=value*value;}
        REQUIRE(energy>0);
        for(unsigned partition:{1,7,128,512,65536,0}){auto actual=editedTimeline(rate,partition);REQUIRE(actual.decisions==expected.decisions && actual.engine==expected.engine && actual.drops==expected.drops);
            for(unsigned frame=0;frame<rate;++frame)for(unsigned ch=0;ch<2;++ch)maxError=std::max(maxError,std::abs(actual.audio[frame][ch]-expected.audio[frame][ch]));REQUIRE(maxError<=1e-5);}
        std::cout<<std::setprecision(17)<<"EDITED_PIPELINE rate="<<rate<<" frames="<<rate<<" decisions="<<expected.decisions.size()<<" drops="<<expected.drops<<" peak="<<peak<<" max_aligned_error="<<maxError<<" max_event_error_samples=0 partitions=64,1,7,128,512,65536,seeded-variable\n";
        if(directory.empty())continue;
        auto prefix=directory/('r'+std::to_string(rate));std::ofstream decisions(prefix.string()+"-decisions.csv");REQUIRE(decisions);decisions<<"frame,ordinal,lane,x,u,slice,begin,end,semitones,reverse,level_db,pan,admission\n"<<std::setprecision(17);
        for(const auto& d:expected.decisions){const auto& e=d.event;decisions<<d.frame<<','<<e.ordinal<<','<<e.lane<<','<<e.x<<','<<e.u<<','<<e.slice<<','<<e.begin<<','<<e.end<<','<<e.semitones<<','<<e.reverse<<','<<e.levelDb<<','<<e.pan<<','<<int(d.admission)<<'\n';}decisions.close();REQUIRE(decisions);
        std::ofstream audio(prefix.string()+"-stereo.f64le",std::ios::binary);REQUIRE(audio);for(auto frame:expected.audio)for(auto value:frame){auto bits=std::bit_cast<std::uint64_t>(value);for(unsigned byte=0;byte<8;++byte)audio.put(char(bits>>(byte*8)));}audio.close();REQUIRE(audio);
    }
}
}
