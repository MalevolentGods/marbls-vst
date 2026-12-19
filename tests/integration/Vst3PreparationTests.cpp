// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginFixture.h"
#include "dsp/SincReader.h"
#include <algorithm>

using namespace marbls;
using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {
constexpr double pitches[]{-12.,0.,12.};
constexpr unsigned paths=2*std::size(pitches);
unsigned prepares{},reads{};
bool valid=true;
}

// This executable supplies the reader symbols instead of pulling SincReader.cpp
// from the static archive. No hooks or counters in the production render path.
bool dsp::SincReader::prepare(const sample::SampleAsset& asset,std::uint64_t first,
                              std::uint64_t last,bool backward,unsigned rate,double pitch) noexcept {
    const auto* pcm=std::get_if<sample::IntegerPlanes>(&asset.pcm);
    const auto path=prepares%paths;
    valid &= reads==2*prepares && asset.identity.layout==state::Layout::LeftRight &&
             asset.identity.rate==48000 && asset.identity.frames==128 &&
             first==0 && last==128 && backward==(path>=std::size(pitches)) &&
             rate==48000 && pitch==pitches[path%std::size(pitches)] && pcm;
    if(pcm)for(const auto& channel:*pcm)
        valid &= channel.size()==128 && std::all_of(channel.begin(),channel.end(),[](auto x){return x!=0;});
    ++prepares;
    return true;
}

dsp::SincReader::Frames dsp::SincReader::readFour(std::uint64_t index) const noexcept {
    valid &= prepares==reads/2+1 && index==(reads%2?40:0);
    ++reads;
    Frames result{};
    for(auto& frame:result)frame.fill(0.03125);
    return result;
}

int main(){
    return test::run("only valid off-audio setups exercise all six non-silent octave and direction paths",[]{
        auto factory=owned(GetPluginFactory());
        test::Vst3Harness host(*factory,test::processorClass());
        auto& processor=host.processor();
        ProcessSetup setup{kRealtime,kSample32,128,0};
        REQUIRE(processor.setupProcessing(setup)==kInvalidArgument);
        REQUIRE(prepares==0 && reads==0);
        for(unsigned pass=1;pass<=2;++pass){
            setup.sampleRate=pass==1?48000:96000;
            REQUIRE(processor.setupProcessing(setup)==kResultOk);
            REQUIRE(prepares==paths*pass && reads==2*paths*pass && valid);
            REQUIRE(host.component().setActive(true)==kResultOk);
            REQUIRE(processor.setProcessing(true)==kResultOk);
            REQUIRE(processor.setupProcessing(setup)==kInvalidArgument);
            REQUIRE(processor.setProcessing(false)==kResultOk);
            REQUIRE(host.component().setActive(false)==kResultOk);
            REQUIRE(prepares==paths*pass && reads==2*paths*pass);
        }
        host.prepare(48000,128,kSample32);
        auto transport=test::context(0);
        host.data().processContext=&transport;
        REQUIRE(host.process(128)==kResultOk);
        REQUIRE(test::energy(host,128)==0);
        host.stop();
        REQUIRE(prepares==3*paths && reads==6*paths && valid);
    });
}
