// SPDX-License-Identifier: AGPL-3.0-only
#include "PlaybackFixture.h"
#include <limits>
using namespace marbls;
int main(){int failures=0;
    failures+=test::run("silent blocks advance gain exactly through ramps and retargets",[]{
        dsp::OutputStage reference,fast;
        REQUIRE(reference.prepare(48000) && fast.prepare(48000));
        for(unsigned frames:{0u,1u,128u,239u,240u,1024u}){
            double db=frames%2?-37.:0.;
            REQUIRE(reference.setGainDb(db) && fast.setGainDb(db));
            for(unsigned i=0;i<frames;++i)reference.process64({});
            fast.advanceSilence(frames);
            REQUIRE(reference.process64({.4,-.8})==fast.process64({.4,-.8}));
        }
    });
    failures+=test::run("default minus twelve dB and specified memoryless transfer",[]{
        dsp::OutputStage stage;auto gain=std::pow(10.,-12./20),c=dsp::OutputStage::ceiling;
        for(double x:{-2.,-.5,0.,.1,1.,100.}){auto y=stage.process64({x,-x});REQUIRE(std::abs(y[0]-c*std::tanh(x*gain/c))<1e-14);REQUIRE(y[1]==-y[0]);}
        REQUIRE(stage.setGainDb(0));REQUIRE(std::abs(stage.process64({.1,0})[0]-c*std::tanh(.1/c))<1e-14);
        REQUIRE(!stage.setGainDb(1) && !stage.setGainDb(std::numeric_limits<double>::quiet_NaN()));
    });
    failures+=test::run("finite double and float sample peaks never exceed minus one dBFS",[]{
        dsp::OutputStage stage;REQUIRE(stage.setGainDb(0));test::resetGuards();bool okay=true;
        {test::RealtimeScope rt;for(double x:{-1e308,-1e20,-24.,-1.,0.,1.,24.,1e20,1e308}){
            auto a=stage.process64({x,-x});auto b=stage.process32({x,-x});
            for(auto v:a)okay &= std::isfinite(v) && std::abs(v)<=dsp::OutputStage::ceiling;
            for(auto v:b)okay &= std::isfinite(v) && std::abs(double(v))<=dsp::OutputStage::ceiling;
        }}REQUIRE(okay && test::guardCounts().clean());
    });
    failures+=test::run("nonfinite input becomes silence with a latched diagnostic",[]{
        for(double invalid:{std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}){
            dsp::OutputStage stage;REQUIRE(stage.process64({invalid,0})==std::array<double,2>{});REQUIRE(stage.nonfiniteObserved());
            stage.process64({.1,.2});REQUIRE(stage.nonfiniteObserved());
            REQUIRE(stage.process32({0,invalid})==std::array<float,2>{});
        }
    });
    failures+=test::run("raised cosine endpoints scale to short fixed spans",[]{
        for(auto frames:{1u,2u,4u,100u,1000u}){dsp::Envelope envelope;REQUIRE(envelope.prepare(frames,48000,5,5));
            REQUIRE(envelope.value(0)==0 && envelope.value(frames-1)==0 && envelope.value(frames)==0);
            for(unsigned n=0;n<frames;++n){auto value=envelope.value(n);REQUIRE(value>=0 && value<=1);REQUIRE(std::abs(value-envelope.value(frames-1-n))<1e-14);}
            if(frames>=4)REQUIRE(envelope.value(frames/2)>0);
        }
        dsp::Envelope envelope;REQUIRE(envelope.prepare(1000,48000,5,5));
        REQUIRE(std::abs(envelope.value(120)-.5)<1e-14 && envelope.value(240)==1 && envelope.value(759)==1);
    });
    return failures?1:0;
}
