// SPDX-License-Identifier: AGPL-3.0-only
#include "StateFixture.h"
#include "control/LaneMapping.h"
#include "RealtimeGuards.h"
#include <cmath>
using namespace marbls;using F=plugin::LaneField;
namespace {
void set(state::PatchState& p,unsigned lane,F field,double value){REQUIRE(plugin::setParameter(p.controls,*plugin::laneParameter(lane,field),value));}
state::PatchState patch(){auto p=test::savedPatch();p.region={7,1607};REQUIRE(state::equalSlices(p.sample,p.region,16,p.slices));
    for(unsigned lane=0;lane<3;++lane)set(p,lane,F::Enabled,1);return p;}
}
int main(){int failures=0;
    constexpr std::array<std::array<double,3>,3> voltages{{{0,1,2},{0,2.5,5},{-5,0,5}}};
    constexpr std::array<std::array<double,3>,3> pitches{{{0,12,24},{0,24,24},{-24,0,24}}};
    for(unsigned lane=0;lane<3;++lane)for(unsigned range=0;range<3;++range){
        failures+=test::run("full amounts explicit low midpoint high range "+std::to_string(range)+" lane "+std::to_string(lane),[&]{
            auto p=patch();REQUIRE(plugin::setParameter(p.controls,0x10c,range));set(p,lane,F::PitchAmount,1);set(p,lane,F::LengthAmount,1);set(p,lane,F::ReverseAmount,1);
            constexpr std::array<unsigned,3> index{0,8,15},extent{100,50,1};
            for(unsigned point=0;point<3;++point){std::array<double,3> x{123,-456,789};x[lane]=voltages[range][point];auto event=control::mapEvent(p,{1,42},lane,x,.75);REQUIRE(event);
                REQUIRE(event->generation==sample::Generation{1,42} && event->lane==lane && event->slice==index[point]);
                REQUIRE(event->x==x[lane] && event->u==point*.5 && event->semitones==pitches[range][point] && event->reverse);
                REQUIRE(event->end==7+100*(index[point]+1) && event->begin==event->end-extent[point] && event->velocity==.75);
            }
        });
        failures+=test::run("zero amounts retain every base value range "+std::to_string(range)+" lane "+std::to_string(lane),[&]{
            auto p=patch();REQUIRE(plugin::setParameter(p.controls,0x10c,range));set(p,lane,F::PositionAmount,0);set(p,lane,F::Transpose,3.25);set(p,lane,F::Length,.37);set(p,lane,F::Direction,1);
            for(double v:voltages[range]){std::array<double,3> x{};x[lane]=v;auto event=control::mapEvent(p,{0,1},lane,x);REQUIRE(event);
                REQUIRE(event->slice==8 && event->semitones==3.25 && event->reverse && event->end==907 && event->begin==870);
            }
        });
    }
    failures+=test::run("fractional pitch and intermediate amounts share the same corresponding X",[]{
        auto p=patch();set(p,1,F::Position,.25);set(p,1,F::PositionAmount,.5);set(p,1,F::Transpose,-2.5);set(p,1,F::PitchAmount,.125);
        set(p,1,F::Length,.8);set(p,1,F::LengthAmount,.5);set(p,1,F::ReverseAmount,.25);auto event=control::mapEvent(p,{0,1},1,{-5,2.5,5});REQUIRE(event);
        REQUIRE(event->u==.75 && event->slice==6 && event->semitones==1.25 && event->reverse && event->begin==657 && event->end==707);
        auto justBelow=control::mapEvent(p,{0,1},1,{0,2.5-1e-12,0});REQUIRE(justBelow && !justBelow->reverse);
    });
    failures+=test::run("position pitch length and voltage clamp at declared endpoints",[]{
        auto p=patch();set(p,0,F::Position,0);set(p,0,F::Transpose,-24);set(p,0,F::PitchAmount,1);set(p,0,F::Length,.01);set(p,0,F::LengthAmount,1);
        auto low=control::mapEvent(p,{0,1},0,{-100,0,0});REQUIRE(low && low->slice==0 && low->u==0 && low->semitones==-24 && low->begin==7 && low->end==8);
        set(p,0,F::Position,1);set(p,0,F::Transpose,24);auto high=control::mapEvent(p,{0,1},0,{100,0,0});
        REQUIRE(high && high->slice==15 && high->u==1 && high->semitones==24 && high->begin==1507 && high->end==1508);
    });
    failures+=test::run("reverse flips base direction at threshold and amount zero never flips",[]{
        auto p=patch();set(p,2,F::Direction,1);set(p,2,F::ReverseAmount,.5);
        auto below=control::mapEvent(p,{0,1},2,{0,0,-.001}),at=control::mapEvent(p,{0,1},2,{0,0,0});REQUIRE(below && at && below->reverse && !at->reverse);
        set(p,2,F::ReverseAmount,0);auto endpoint=control::mapEvent(p,{0,1},2,{0,0,5});REQUIRE(endpoint && endpoint->reverse);
        set(p,2,F::Direction,0);endpoint=control::mapEvent(p,{0,1},2,{0,0,5});REQUIRE(endpoint && !endpoint->reverse);
    });
    failures+=test::run("one-frame extent remains one frame in either direction at minimum length",[]{
        auto p=patch();p.region={55,56};REQUIRE(state::equalSlices(p.sample,p.region,64,p.slices));set(p,0,F::Length,.01);set(p,0,F::LengthAmount,1);
        for(unsigned direction:{0,1}){set(p,0,F::Direction,direction);auto event=control::mapEvent(p,{0,1},0,{5,0,0});REQUIRE(event && event->slice==0 && event->begin==55 && event->end==56);}
    });
    failures+=test::run("level pan fades and velocity latch without mutating patch or another lane",[]{
        auto p=patch();set(p,1,F::LevelDb,-7.5);set(p,1,F::Pan,.35);REQUIRE(plugin::setParameter(p.controls,0x203,13));REQUIRE(plugin::setParameter(p.controls,0x204,29));
        auto untouched=p;auto a=control::mapEvent(p,{0,1},1,{1,2,3},.1234);REQUIRE(a && a->levelDb==-7.5 && a->pan==.35 && a->fadeInMs==13 && a->fadeOutMs==29 && a->velocity==.1234 && p==untouched);
        set(p,2,F::PitchAmount,1);set(p,2,F::Position,.9);auto b=control::mapEvent(p,{0,1},1,{-INFINITY,2,NAN},.1234);REQUIRE(b && *a==*b);
    });
    failures+=test::run("matching inputs are exact across repeated guarded calls with no RNG mutation",[]{
        auto p=patch();auto original=p;auto expected=control::mapEvent(p,{1,3},1,{0,.7125,0});REQUIRE(expected);bool equal=true;test::resetGuards();
        {test::RealtimeScope rt;for(unsigned n=0;n<4096;++n){auto event=control::mapEvent(p,{1,3},1,{0,.7125,0});equal&=event && *event==*expected;}}
        REQUIRE(equal && p==original && test::guardCounts().clean());
    });
    failures+=test::run("disabled lanes malformed geometry nonfinite corresponding X and invalid gain reject",[]{
        auto p=patch();set(p,1,F::Enabled,0);REQUIRE(!control::mapEvent(p,{0,1},1,{0,0,0}));set(p,1,F::Enabled,1);
        REQUIRE(!control::mapEvent(p,{0,1},1,{0,NAN,0}));REQUIRE(!control::mapEvent(p,{},1,{0,0,0}));REQUIRE(!control::mapEvent(p,{0,1},3,{0,0,0}));
        for(double velocity:{-1.,1.1,double(INFINITY)})REQUIRE(!control::mapEvent(p,{0,1},1,{0,0,0},velocity));
        p.slices.boundaries[1]=p.slices.boundaries[0];REQUIRE(!control::mapEvent(p,{0,1},1,{0,0,0}));
    });
    return failures?1:0;
}
