// SPDX-License-Identifier: AGPL-3.0-only
#include "PlaybackFixture.h"
#include <numbers>
using namespace marbls;
int main(){int failures=0;
    for(unsigned rate:{44100,48000,88200,96000,176400,192000})failures+=test::run("output five-ms amplitude ramp at "+std::to_string(rate),[&]{
        dsp::OutputStage output;REQUIRE(output.prepare(rate));REQUIRE(output.setGainDb(0));auto count=static_cast<unsigned>(std::ceil(rate*.005));
        const auto from=std::pow(10.,-12./20),c=dsp::OutputStage::ceiling;
        for(unsigned i=1;i<=count+10;++i){auto result=output.process64({.001,-.001});auto observed=c*std::atanh(result[0]/c)/.001;
            const auto expected=from+(1-from)*std::min(1.,double(i)/count);REQUIRE(std::abs(observed-expected)<1e-12 && result[1]==-result[0]);}
    });
    failures+=test::run("same output target does not restart and retargeting begins at current gain",[]{
        dsp::OutputStage output;REQUIRE(output.prepare(48000));REQUIRE(output.setGainDb(0));
        const auto from=std::pow(10.,-12./20),c=dsp::OutputStage::ceiling;
        for(unsigned i=1;i<=240;++i){REQUIRE(output.setGainDb(0));auto y=output.process64({.001,0});REQUIRE(std::abs(c*std::atanh(y[0]/c)/.001-(from+(1-from)*i/240))<1e-12);}
        REQUIRE(output.setGainDb(-60));for(unsigned i=0;i<120;++i)output.process64({.001,0});auto pivot=.5005;
        REQUIRE(output.setGainDb(0));auto y=output.process64({.001,0});REQUIRE(std::abs(c*std::atanh(y[0]/c)/.001-(pivot+(1-pivot)/240))<1e-12);
    });
    failures+=test::run("lane gain and stereo balance ramp existing voices without swapping channels",[]{
        auto asset=test::constantAsset(2);dsp::VoicePool edited,reference;auto event=test::fullEvent(asset);
        REQUIRE(edited.start(asset,event,48000)==dsp::VoiceAdmission::Started && reference.start(asset,event,48000)==dsp::VoiceAdmission::Started);
        for(unsigned i=0;i<500;++i){edited.render();reference.render();}REQUIRE(edited.setLaneGainPan(1,-6.020599913279624,1));
        for(unsigned i=1;i<=240;++i){auto actual=edited.render(),dry=reference.render();auto progress=i/240.,gain=1-.5*progress;
            REQUIRE(std::abs(actual[0]-dry[0]*gain*std::cos(progress*std::numbers::pi/2))<1e-12);
            REQUIRE(std::abs(actual[1]-dry[1]*gain)<1e-12);}
    });
    failures+=test::run("mono panning keeps equal power during a five-ms pan ramp",[]{
        auto asset=test::constantAsset(1);dsp::VoicePool voices;REQUIRE(voices.start(asset,test::fullEvent(asset),48000)==dsp::VoiceAdmission::Started);
        for(unsigned i=0;i<500;++i)voices.render();REQUIRE(voices.setLaneGainPan(1,0,1));
        for(unsigned i=1;i<=240;++i){auto y=voices.render();auto theta=(1+i/240.)*std::numbers::pi/4;
            REQUIRE(std::abs(y[0]-std::cos(theta))<1e-12 && std::abs(y[1]-std::sin(theta))<1e-12);
            REQUIRE(std::abs(y[0]*y[0]+y[1]*y[1]-1)<1e-12);}
    });
    failures+=test::run("gain pan output ramps are exact across block splits and guarded",[]{
        auto render=[](unsigned partition){auto asset=test::constantAsset(2,4000);dsp::VoicePool voices;dsp::OutputStage output;
            REQUIRE(output.prepare(48000));REQUIRE(voices.start(asset,test::fullEvent(asset),48000)==dsp::VoiceAdmission::Started);
            std::vector<std::array<double,2>> result(3000);test::resetGuards();bool okay=true;unsigned at=0;
            {test::RealtimeScope guard;while(at<result.size()){auto end=std::min<unsigned>(result.size(),at+partition);for(;at<end;++at){
                if(at==513)okay&=voices.setLaneGainPan(1,-18,-.75);if(at==601)okay&=output.setGainDb(-1);if(at==700)okay&=voices.setLaneGainPan(1,-3,.5);
                result[at]=output.process64(voices.render());}}}
            REQUIRE(okay && test::guardCounts().clean());return result;};
        auto expected=render(1);for(unsigned partition:{7,64,128,512,4096})REQUIRE(render(partition)==expected);
        double jump=0;for(unsigned i=1;i<expected.size();++i)for(unsigned c=0;c<2;++c)jump=std::max(jump,std::abs(expected[i][c]-expected[i-1][c]));REQUIRE(jump<=.01);
    });
    failures+=test::run("invalid gain or pan leaves the active ramp unchanged",[]{
        auto asset=test::constantAsset(2);dsp::VoicePool a,b;auto event=test::fullEvent(asset);
        REQUIRE(a.start(asset,event,48000)==dsp::VoiceAdmission::Started && b.start(asset,event,48000)==dsp::VoiceAdmission::Started);
        REQUIRE(a.setLaneGainPan(1,-12,.5) && b.setLaneGainPan(1,-12,.5));
        REQUIRE(!a.setLaneGainPan(3,-12,0) && !a.setLaneGainPan(1,1,0) && !a.setLaneGainPan(1,-12,1.1) && !a.setLaneGainPan(1,NAN,0));
        for(unsigned i=0;i<1000;++i)REQUIRE(a.render()==b.render());
    });
    return failures?1:0;
}
