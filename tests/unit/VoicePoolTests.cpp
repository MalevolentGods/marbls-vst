// SPDX-License-Identifier: AGPL-3.0-only
#include "PlaybackFixture.h"
#include "control/MarblesEngine.h"
#include <bit>
using namespace marbls;
int main(){int failures=0;
    failures+=test::run("lowering and raising the limit preserves existing one shots",[]{
        auto asset=test::constantAsset(1,48000);auto patch=test::defaultPatch(asset);dsp::VoicePool voices;
        auto event=control::mapEvent(patch,{0,1},1,{});REQUIRE(event);
        for(unsigned i=0;i<4;++i)REQUIRE(voices.start(asset,*event,48000)==dsp::VoiceAdmission::Started);
        REQUIRE(plugin::setParameter(patch.controls,0x32b,1));
        event=control::mapEvent(patch,{0,1},1,{});REQUIRE(event);
        REQUIRE(voices.start(asset,*event,48000)==dsp::VoiceAdmission::Full && voices.laneCount(1)==4);
        auto audition=control::auditionEvent(patch,{0,1},0,{});REQUIRE(audition);
        REQUIRE(voices.start(asset,*audition,48000)==dsp::VoiceAdmission::Full);
        REQUIRE(plugin::setParameter(patch.controls,0x32b,5));
        event=control::mapEvent(patch,{0,1},1,{});REQUIRE(event);
        REQUIRE(voices.start(asset,*event,48000)==dsp::VoiceAdmission::Started);
        event->polyphony=0;REQUIRE(voices.start(asset,*event,48000)==dsp::VoiceAdmission::Invalid);
        event->polyphony=9;REQUIRE(voices.start(asset,*event,48000)==dsp::VoiceAdmission::Invalid);
    });
    failures+=test::run("adjustable lane polyphony admits only the selected overlap",[]{
        auto asset=test::constantAsset(1,48000);auto patch=test::defaultPatch(asset);
        for(unsigned limit=1;limit<=8;++limit){
            REQUIRE(plugin::setParameter(patch.controls,0x32b,limit));
            auto event=control::mapEvent(patch,{0,1},1,{});REQUIRE(event);
            dsp::VoicePool voices;
            for(unsigned i=0;i<limit;++i)REQUIRE(voices.start(asset,*event,48000)==dsp::VoiceAdmission::Started);
            REQUIRE(voices.start(asset,*event,48000)==dsp::VoiceAdmission::Full);
            REQUIRE(voices.laneCount(1)==limit && voices.overloads()==1);
            REQUIRE(voices.start(asset,test::fullEvent(asset,0),48000)==dsp::VoiceAdmission::Started);
            voices.releaseLane(1);
            REQUIRE(voices.start(asset,*event,48000)==dsp::VoiceAdmission::Full);
            for(unsigned i=0;i<240;++i)voices.render();
            REQUIRE(voices.start(asset,*event,48000)==dsp::VoiceAdmission::Started);
        }
        REQUIRE(!plugin::setParameter(patch.controls,0x32b,0));
        REQUIRE(!plugin::setParameter(patch.controls,0x32b,9));
        REQUIRE(!plugin::setParameter(patch.controls,0x32b,1.5));
    });
    failures+=test::run("characterize existing initial region and parameter defaults",[]{
        for(unsigned frames:{1,3,16,17,48000}){auto asset=test::constantAsset(1,frames);auto patch=test::defaultPatch(asset);
            REQUIRE(patch.slices.count==std::min(16u,frames));REQUIRE(patch.slices.boundaries[0]==0 && patch.slices.boundaries[patch.slices.count]==frames);
            REQUIRE(test::parameter(patch.controls,plugin::ParameterId::OutputDb)==-12);
            REQUIRE(test::parameter(patch.controls,plugin::ParameterId::FadeInMs)==5 && test::parameter(patch.controls,plugin::ParameterId::FadeOutMs)==5);
        }
    });
    failures+=test::run("lane 2 selects its corresponding X with default sixteen slices",[]{
        auto asset=test::constantAsset();auto patch=test::defaultPatch(asset);
        for(auto pair:{std::pair{-5.,0u},std::pair{0.,8u},std::pair{5.,15u}}){
            std::array<double,3> x{4.9,pair.first,-4.9};auto saved=x;auto event=control::mapDefaultEvent(patch,{0,1},1,x);
            REQUIRE(event && event->slice==pair.second && event->x==pair.first && event->lane==1);
            REQUIRE(event->begin==patch.slices.boundaries[pair.second] && event->end==patch.slices.boundaries[pair.second+1]);
            REQUIRE(!event->reverse && event->semitones==0 && event->velocity==1 && event->fadeInMs==5 && event->fadeOutMs==5);
            REQUIRE(!control::mapDefaultEvent(patch,{0,1},0,x) && !control::mapDefaultEvent(patch,{0,1},2,x));REQUIRE(x==saved);
        }
    });
    failures+=test::run("eight voices per lane including releases and twenty-four total",[]{
        auto asset=test::constantAsset(2,48000);dsp::VoicePool voices;test::resetGuards();bool okay=true;
        {test::RealtimeScope rt;
            for(unsigned lane=0;lane<3;++lane)for(unsigned i=0;i<8;++i)okay &= voices.start(asset,test::fullEvent(asset,lane),48000)==dsp::VoiceAdmission::Started;
            okay &= voices.activeCount()==24 && voices.laneCount(1)==8 && voices.references({0,1});
            okay &= voices.start(asset,test::fullEvent(asset),48000)==dsp::VoiceAdmission::Full;
            for(unsigned i=0;i<500;++i)voices.render();voices.releaseAll();
            okay &= voices.activeCount()==24 && voices.start(asset,test::fullEvent(asset),48000)==dsp::VoiceAdmission::Full;
            for(unsigned i=0;i<2400;++i)voices.render();
            okay &= voices.activeCount()==0 && !voices.references({0,1}) && voices.overloads()==2;
            okay &= voices.start(asset,test::fullEvent(asset),48000)==dsp::VoiceAdmission::Started;
        }
        REQUIRE(okay && test::guardCounts().clean());
    });
    failures+=test::run("voice termination uses the fixed output count in either direction",[]{
        for(bool reverse:{false,true})for(unsigned frames:{1,2,3,100})for(double pitch:{-24.,-7.37,0.,24.}){
            auto asset=test::constantAsset(1,frames);auto event=test::fullEvent(asset);event.reverse=reverse;event.semitones=pitch;
            dsp::VoicePool voices;REQUIRE(voices.start(asset,event,48000)==dsp::VoiceAdmission::Started);
            auto count=std::uint64_t(std::ceil(frames/std::exp2(pitch/12)));
            if(frames==100 && pitch==-24)REQUIRE(count==400);
            for(std::uint64_t n=0;n<count;++n){REQUIRE(voices.activeCount()==1);auto y=voices.render();REQUIRE(std::isfinite(y[0]));}
            REQUIRE(voices.activeCount()==0 && voices.render()==std::array<double,2>{});
        }
    });
    failures+=test::run("capacity drops never perturb later generator output",[]{
        auto asset=test::constantAsset(1,48000);auto patch=test::defaultPatch(asset);dsp::VoicePool voices;
        for(unsigned i=0;i<8;++i)REQUIRE(voices.start(asset,test::fullEvent(asset),48000)==dsp::VoiceAdmission::Started);
        control::MarblesEngine baseline,candidate;baseline.init(195);candidate.init(195);control::EngineParameters parameters;
        for(unsigned block=0;block<64;++block){control::EngineInput input;for(unsigned i=0;i<5;++i)input.ppq[i]=(block*5+i)*2./32000;
            control::EngineOutput a,b;baseline.process(parameters,input,a);candidate.process(parameters,input,b);
            for(unsigned i=0;i<5;++i){std::array<double,3> x{};for(unsigned lane=0;lane<3;++lane){
                REQUIRE(std::bit_cast<std::uint32_t>(a.volts[i][lane])==std::bit_cast<std::uint32_t>(b.volts[i][lane]));
                REQUIRE(a.gates[i][lane]==b.gates[i][lane]);x[lane]=b.volts[i][lane];}
                auto event=control::mapDefaultEvent(patch,{0,1},1,x);REQUIRE(event);
                REQUIRE(voices.start(asset,*event,48000)==dsp::VoiceAdmission::Full);
            }
        }
        REQUIRE(voices.overloads()==320);
    });
    failures+=test::run("invalid admission leaves sounding voices unchanged",[]{
        auto asset=test::constantAsset();dsp::VoicePool voices;auto event=test::fullEvent(asset);
        REQUIRE(voices.start(asset,event,48000)==dsp::VoiceAdmission::Started);
        for(unsigned kind=0;kind<5;++kind){auto bad=event;if(kind==0)bad.lane=3;if(kind==1)bad.begin=bad.end;if(kind==2)bad.end++;if(kind==3)bad.velocity=1.1;if(kind==4)bad.generation={};
            REQUIRE(voices.start(asset,bad,48000)==dsp::VoiceAdmission::Invalid && voices.activeCount()==1);
        }
        voices.releaseGeneration({1,99});REQUIRE(voices.activeCount()==1);voices.clear();REQUIRE(voices.activeCount()==0);
    });
    return failures?1:0;
}
