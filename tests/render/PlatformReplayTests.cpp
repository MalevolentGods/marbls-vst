// SPDX-License-Identifier: AGPL-3.0-only
#include "ClockBridgeFixture.h"
#include "StateFixture.h"
#include "dsp/VoicePool.h"
#include "dsp/OutputStage.h"
#include <cmath>
#include <fstream>

using namespace marbls;
namespace {
constexpr unsigned rate=48000, frames=16*4*rate/2; // 16 bars, 4/4, 120 BPM
struct Decision {
    std::uint64_t frame,lane,slice,begin,end,reverse,pitch;
};
static_assert(sizeof(Decision)==7*sizeof(std::uint64_t));
struct Replay {
    std::vector<Decision> events;
    std::vector<std::array<float,2>> pcm;
};
Replay renderPass(control::ClockBridge& clock,const state::PatchState& patch,const sample::SampleAsset& sample) {
    clock.start(true);
    Replay pass;
    pass.pcm.reserve(frames);
    dsp::VoicePool voices;
    dsp::OutputStage output;
    REQUIRE(output.prepare(rate));
    std::vector<control::ControlDelivery> deliveries;
    deliveries.reserve(1);
    auto sink=test::collect(deliveries);
    for(unsigned i=0;i<frames;++i) {
        deliveries.clear();
        REQUIRE(clock.advance(test::inputAtHost(i,rate),sink));
        for(auto& d:deliveries) {
            auto& v=d.frame.volts;
            for(unsigned lane=0;lane<3;++lane)if(d.rising[lane]) {
                auto event=control::mapEvent(patch,{0,1},lane,{v[0],v[1],v[2]});
                if(!event)continue;
                auto& e=*event;
                pass.events.push_back({i,lane,e.slice,e.begin,e.end,e.reverse,std::bit_cast<std::uint64_t>(e.semitones)});
                REQUIRE(voices.start(sample,e,rate)==dsp::VoiceAdmission::Started);
            }
        }
        pass.pcm.push_back(output.process32(voices.render()));
    }
    REQUIRE(!pass.events.empty() && !output.nonfiniteObserved());
    REQUIRE(std::any_of(pass.pcm.begin(),pass.pcm.end(),[](auto frame){return std::abs(frame[0])>0.001;}));
    return pass;
}
void compare(const Replay& a,const Replay& b) {
    REQUIRE(a.events.size()==b.events.size() && a.pcm.size()==b.pcm.size());
    for(std::size_t i=0;i<a.events.size();++i) {
        auto x=a.events[i],y=b.events[i];
        REQUIRE(std::max(x.frame,y.frame)-std::min(x.frame,y.frame)<=1);
        REQUIRE(x.lane==y.lane && x.slice==y.slice && x.begin==y.begin && x.end==y.end &&
                x.reverse==y.reverse && x.pitch==y.pitch);
    }
    for(unsigned i=0;i<frames;++i)for(unsigned ch=0;ch<2;++ch)
        REQUIRE(std::abs(double(a.pcm[i][ch])-b.pcm[i][ch])<=1e-5);
}
}
int main(int argc,char** argv) {
    return test::run("ten Repeatable 16-bar decisions and stereo renders",[&] {
        auto patch=test::savedPatch();
        for(unsigned lane=0;lane<3;++lane) {
            auto set=[&](plugin::LaneField field,double value) {
                patch.controls.values[*plugin::parameterIndex(*plugin::laneParameter(lane,field))]=value;
            };
            set(plugin::LaneField::Enabled,1);
            set(plugin::LaneField::ReverseAmount,.5);
            set(plugin::LaneField::PitchAmount,.25);
        }
        sample::IntegerPlanes planes;
        for(unsigned c=0;c<2;++c)for(unsigned i=0;i<patch.sample.frames;++i)
            planes[c].push_back(std::bit_cast<std::int32_t>((i+1u)*(c?15485863u:32452843u)));
        sample::SampleAsset sample(patch.sample,patch.provenance,std::move(planes));
        control::ClockBridge clock;
        REQUIRE(clock.prepare(rate,42));
        auto baseline=renderPass(clock,patch,sample);
        std::cout<<baseline.events.size()<<" decisions and "<<frames<<" frames per pass\n";
        // Both target ABIs use little-endian binary32 and uint64_t. Read exactly
        // the local counts, with no untrusted sizes, padding or fitted offset.
        if(argc==3 && std::string_view(argv[1])=="--write") {
            REQUIRE(!std::filesystem::exists(argv[2]));
            std::ofstream file(argv[2],std::ios::binary);
            file.write(reinterpret_cast<const char*>(baseline.events.data()),baseline.events.size()*sizeof(Decision));
            file.write(reinterpret_cast<const char*>(baseline.pcm.data()),frames*2*sizeof(float));
            file.close(); REQUIRE(file);
        } else if(argc==3 && std::string_view(argv[1])=="--compare") {
            std::ifstream file(argv[2],std::ios::binary);
            auto remote=baseline;
            file.read(reinterpret_cast<char*>(remote.events.data()),remote.events.size()*sizeof(Decision));
            file.read(reinterpret_cast<char*>(remote.pcm.data()),frames*2*sizeof(float));
            REQUIRE(file && file.peek()==EOF);
            compare(remote,baseline);
            baseline=std::move(remote);
        } else REQUIRE(argc==1);
        for(unsigned run=1;run<10;++run)compare(baseline,renderPass(clock,patch,sample));
    });
}
