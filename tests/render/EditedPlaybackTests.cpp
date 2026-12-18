// SPDX-License-Identifier: AGPL-3.0-only
#include "PlaybackFixture.h"
#include "PluginFixture.h"
#include <numbers>
#include "EditedRenderQualification.h"
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
int main(int argc,char** argv){
    if(argc>1 && std::string_view(argv[1])=="qualify")return test::run("edited pipeline qualification",[&]{test::editedQualification(argc>2?argv[2]:"");});
    int failures=0;
    failures+=test::run("existing converted durations retain fixed counts in both directions",[]{
        for(unsigned sourceRate:{48000,192000})for(unsigned host:{44100,48000,88200,96000,176400,192000})for(double pitch:{-24.,-12.,0.,7.37,12.,24.})for(unsigned extent:{1,2,100})for(bool reverse:{false,true}){
            auto asset=test::constantAsset(1,extent,sourceRate);auto event=test::fullEvent(asset);event.reverse=reverse;event.semitones=pitch;
            dsp::VoicePool voices;REQUIRE(voices.start(asset,event,host)==dsp::VoiceAdmission::Started);
            auto count=static_cast<std::uint64_t>(std::ceil(extent/(double(sourceRate)/host*std::exp2(pitch/12))));double energy=0;
            for(std::uint64_t n=0;n<count;++n){REQUIRE(voices.activeCount()==1);auto y=voices.render();REQUIRE(std::isfinite(y[0]) && y[0]==y[1]);energy+=y[0]*y[0];}
            REQUIRE(voices.activeCount()==0);if(count<=2)REQUIRE(energy==0);
            if(extent==1 && sourceRate==48000 && host==48000 && pitch==-24)REQUIRE(count==4 && energy>0);
            if(sourceRate==48000 && host==48000 && extent==100 && pitch==-24)REQUIRE(count==400 && energy>0);
        }
    });
    failures+=test::run("event-local source bounds exclude adjacent poison under overlap edits",[]{
        for(bool reverse:{false,true})for(double pitch:{-24.,7.37,24.}){
            auto make=[](float outside){sample::FloatPlanes pcm;pcm[0].resize(120,outside);for(unsigned i=7;i<107;++i)pcm[0][i]=i==7?.7f:i==106?-.3f:0.f;
                state::SampleIdentity id;id.rate=48000;id.frames=120;return sample::SampleAsset(id,{},std::move(pcm));};
            auto clean=make(0),poison=make(1e30);control::MappedEvent event;event.generation={0,1};event.lane=1;event.begin=7;event.end=107;event.reverse=reverse;event.semitones=pitch;
            dsp::VoicePool a,b;REQUIRE(a.start(clean,event,48000)==dsp::VoiceAdmission::Started && b.start(poison,event,48000)==dsp::VoiceAdmission::Started);
            while(a.activeCount()){REQUIRE(a.render()==b.render());}REQUIRE(b.activeCount()==0);
        }
    });
    failures+=test::run("mapped initial level and pan apply to mono and stereo events",[]{
        for(unsigned channels:{1,2})for(double pan:{-1.,0.,1.}){auto asset=test::constantAsset(channels);auto event=test::fullEvent(asset);event.levelDb=-6.020599913279624;event.pan=pan;dsp::VoicePool voices;
            REQUIRE(voices.start(asset,event,48000)==dsp::VoiceAdmission::Started);std::array<double,2> y;for(unsigned i=0;i<501;++i)y=voices.render();
            if(channels==1){REQUIRE(std::abs(y[0]-.5*std::cos((pan+1)*std::numbers::pi/4))<1e-12);REQUIRE(std::abs(y[1]-.5*std::sin((pan+1)*std::numbers::pi/4))<1e-12);}
            else{REQUIRE(std::abs(y[0]-.5*(pan>0?std::cos(pan*std::numbers::pi/2):1))<1e-12);REQUIRE(std::abs(y[1]+.25*(pan<0?std::cos(pan*std::numbers::pi/2):1))<1e-12);}
        }
    });
    failures+=test::run("lane mute releases only its voices and releasing voices still occupy capacity",[]{
        auto asset=test::constantAsset(2);dsp::VoicePool voices;
        for(unsigned lane=0;lane<3;++lane)for(unsigned n=0;n<8;++n)REQUIRE(voices.start(asset,test::fullEvent(asset,lane),48000)==dsp::VoiceAdmission::Started);
        for(unsigned n=0;n<500;++n)voices.render();voices.releaseLane(1,1);
        REQUIRE(voices.start(asset,test::fullEvent(asset,1),48000)==dsp::VoiceAdmission::Full && voices.activeCount()==24);
        for(unsigned n=0;n<48;++n)voices.render();REQUIRE(voices.laneCount(1)==0 && voices.laneCount(0)==8 && voices.laneCount(2)==8);
        REQUIRE(voices.start(asset,test::fullEvent(asset,1),48000)==dsp::VoiceAdmission::Started && voices.overloads()==1);
    });
    failures+=test::run("forced release honors configured fade capped at 50 ms and can tighten",[]{
        auto asset=test::constantAsset(1);
        for(double fade:{1.,5.,50.,100.}){dsp::VoicePool voices;REQUIRE(voices.start(asset,test::fullEvent(asset),48000)==dsp::VoiceAdmission::Started);for(unsigned n=0;n<500;++n)voices.render();
            voices.releaseAll(fade);auto count=unsigned(std::ceil(std::min(fade,50.)*48));for(unsigned n=0;n<count;++n){REQUIRE(voices.activeCount()==1);voices.render();}REQUIRE(voices.activeCount()==0);}
        dsp::VoicePool voices;REQUIRE(voices.start(asset,test::fullEvent(asset),48000)==dsp::VoiceAdmission::Started);for(unsigned n=0;n<500;++n)voices.render();
        voices.releaseAll(50);for(unsigned n=0;n<100;++n)voices.render();voices.releaseAll(1);for(unsigned n=0;n<48;++n)voices.render();REQUIRE(voices.activeCount()==0);
    });
    failures+=test::run("MIDI-origin voices and audition share capacity with ordinary voices",[]{
        auto asset=test::constantAsset(1);dsp::VoicePool voices;auto event=test::fullEvent(asset);event.source=control::EventSource::Midi;
        REQUIRE(voices.start(asset,event,48000)==dsp::VoiceAdmission::Started && voices.midiCount()==1);
        event.source=control::EventSource::Audition;for(unsigned n=0;n<7;++n)REQUIRE(voices.start(asset,event,48000)==dsp::VoiceAdmission::Started);
        REQUIRE(voices.start(asset,event,48000)==dsp::VoiceAdmission::Full && voices.midiCount()==1);voices.releaseAll(1);for(unsigned n=0;n<48;++n)voices.render();REQUIRE(voices.midiCount()==0);
    });
    failures+=test::run("revisioned geometry edits reach the actual processor without resetting generator",[]{
        auto* factory=GetPluginFactory();test::OwnedWave file;test::Vst3Harness host(*factory,test::processorClass());factory->release();auto service=test::session(host.component());test::import(service,file.path);
        host.prepare(48000,128,kSample32);auto c=test::context(0,48000,false);host.data().processContext=&c;REQUIRE(host.process(0)==kResultOk);auto before=test::saved(host);
        REQUIRE(service->setRegion({100,1100}).status==state::AcceptStatus::Accepted);REQUIRE(host.process(0)==kResultOk);
        REQUIRE(service->setSliceCount(4).status==state::AcceptStatus::Accepted);REQUIRE(host.process(0)==kResultOk);
        REQUIRE(service->moveBoundary(1,200).status==state::AcceptStatus::Accepted);REQUIRE(host.process(0)==kResultOk);auto after=test::saved(host);
        REQUIRE(after.region==state::Region{100,1100} && after.slices.count==4 && after.slices.boundaries[1]==200);
        REQUIRE(after.working.engine==before.working.engine && after.working.bridge==before.working.bridge && after.sample==before.sample);
    });
    failures+=test::run("SDK lane mute releases sound while other generator work continues",[]{
        auto* factory=GetPluginFactory();test::OwnedWave file;test::Vst3Harness host(*factory,test::processorClass());factory->release();auto service=test::session(host.component());test::import(service,file.path);host.prepare(48000,128,kSample32);
        bool sounding=false;std::uint64_t position=0;for(unsigned n=0;n<1000 && !sounding;++n){auto c=test::context(position);host.data().processContext=&c;REQUIRE(host.process(128)==kResultOk);position+=128;sounding=test::energy(host,128)>0;}REQUIRE(sounding);
        auto before=test::saved(host);REQUIRE(service->edit(*plugin::laneParameter(1,plugin::LaneField::Enabled),0).status==state::AcceptStatus::Accepted);
        for(unsigned n=0;n<20;++n){auto c=test::context(position);host.data().processContext=&c;REQUIRE(host.process(128)==kResultOk);position+=128;}
        REQUIRE(test::energy(host,128)==0);auto after=test::saved(host);REQUIRE(after.working.bridge.hostSample>before.working.bridge.hostSample);
    });
    return failures?1:0;
}
