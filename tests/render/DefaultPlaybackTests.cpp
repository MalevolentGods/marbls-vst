// SPDX-License-Identifier: AGPL-3.0-only
#include "PlaybackFixture.h"
#include "ClockBridgeFixture.h"
using namespace marbls;
int main(){int failures=0;
    failures+=test::run("default centered mono and unchanged stereo channel order",[]{
        for(unsigned channels:{1,2}){auto asset=test::constantAsset(channels);auto patch=test::defaultPatch(asset);
            auto event=control::mapDefaultEvent(patch,{0,1},1,{5,0,-5});REQUIRE(event);dsp::VoicePool voices;
            REQUIRE(voices.start(asset,*event,48000)==dsp::VoiceAdmission::Started);
            std::array<double,2> y{};for(unsigned n=0;n<=500;++n)y=voices.render();
            auto left=channels==1?std::sqrt(.5):1.,right=channels==1?std::sqrt(.5):-.5;
            REQUIRE(std::abs(y[0]-left)<1e-12 && std::abs(y[1]-right)<1e-12);
        }
    });
    failures+=test::run("default constant boundaries remain below the 48 kHz jump threshold",[]{
        auto asset=test::constantAsset(1,3000);auto patch=test::defaultPatch(asset);auto event=control::mapDefaultEvent(patch,{0,1},1,{0,0,0});REQUIRE(event);
        dsp::VoicePool voices;dsp::OutputStage output;REQUIRE(voices.start(asset,*event,48000)==dsp::VoiceAdmission::Started);
        double previous=0,largest=0,energy=0;
        for(unsigned n=0;n<500;++n){auto y=output.process64(voices.render());largest=std::max(largest,std::abs(y[0]-previous));previous=y[0];energy+=y[0]*y[0];}
        REQUIRE(largest<=.01 && energy>0 && voices.activeCount()==0);
        std::cout << "DEFAULT_BOUNDARY max_jump=" << largest << " energy=" << energy << '\n';
    });
    failures+=test::run("one-output-frame silence and one-source-frame converted events",[]{
        for(unsigned host:{48000,192000}){auto asset=test::constantAsset(1,1);auto patch=test::defaultPatch(asset);auto event=control::mapDefaultEvent(patch,{0,1},1,{0,0,0});REQUIRE(event);
            dsp::VoicePool voices;REQUIRE(voices.start(asset,*event,host)==dsp::VoiceAdmission::Started);double energy=0;
            for(unsigned n=0;n<host/48000;++n){auto y=voices.render();energy+=y[0]*y[0];}
            REQUIRE(voices.activeCount()==0);if(host==48000)REQUIRE(energy==0);else REQUIRE(energy>0);
        }
    });
    failures+=test::run("maximum overlap and large finite samples remain bounded after output conversion",[]{
        auto asset=test::constantAsset(2,32000,48000,1e30f,-1e30f);dsp::VoicePool voices;dsp::OutputStage output;
        for(unsigned lane=0;lane<3;++lane)for(unsigned i=0;i<8;++i)REQUIRE(voices.start(asset,test::fullEvent(asset,lane),48000)==dsp::VoiceAdmission::Started);
        test::resetGuards();bool bounded=true;double peak=0;
        {test::RealtimeScope rt;for(unsigned n=0;n<1000;++n){auto y=output.process32(voices.render());for(auto v:y){
            bounded &= std::isfinite(v) && std::abs(double(v))<=dsp::OutputStage::ceiling;peak=std::max(peak,std::abs(double(v)));}
        }}REQUIRE(bounded && peak>.89 && test::guardCounts().clean());
    });
    failures+=test::run("default host output has nonzero finite energy and is invariant to block partition",[]{
        auto asset=test::constantAsset(2,32000,48000,.5,-.2);auto patch=test::defaultPatch(asset);
        auto render=[&](unsigned partition){
            control::ClockBridge bridge;REQUIRE(bridge.prepare(48000,42));bridge.start();dsp::VoicePool voices;dsp::OutputStage output;
            struct Context {dsp::VoicePool& voices;const sample::SampleAsset& asset;const state::PatchState& patch;bool okay=true;} context{voices,asset,patch};
            control::ControlSink sink{&context,[](void* p,const control::ControlDelivery& delivery) noexcept{
                auto& c=*static_cast<Context*>(p);std::array<double,3> x{};for(unsigned lane=0;lane<3;++lane)x[lane]=delivery.frame.volts[lane];
                for(unsigned lane=0;lane<3;++lane)if(delivery.rising[lane])if(auto event=control::mapDefaultEvent(c.patch,{0,1},lane,x)){
                    event->ordinal=delivery.frame.ordinal;event->dueSample=delivery.frame.dueSample;
                    c.okay &= c.voices.start(c.asset,*event,48000)!=dsp::VoiceAdmission::Invalid;
                }
            }};
            std::vector<std::array<double,2>> result(48000);unsigned offset=0,random=19;bool okay=true;test::resetGuards();
            {test::RealtimeScope rt;while(offset<result.size()){
                random=random*1664525u+1013904223u;auto count=std::min<unsigned>(partition?partition:1+random%1024,result.size()-offset);
                okay &= bridge.process({},sink);
                for(unsigned i=0;i<count;++i){okay &= bridge.advance(test::inputAtHost(offset+i,48000),sink);result[offset+i]=output.process64(voices.render());}
                offset+=count;
            }}REQUIRE(okay && context.okay && test::guardCounts().clean());return result;
        };
        auto expected=render(64);double energy=0;for(auto y:expected)for(auto value:y){REQUIRE(std::isfinite(value) && std::abs(value)<=dsp::OutputStage::ceiling);energy+=value*value;}
        REQUIRE(energy>0);for(unsigned partition:{1,7,128,512,65536,0})REQUIRE(render(partition)==expected);
    });
    return failures?1:0;
}
