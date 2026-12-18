// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PluginFixture.h"
#include "StateFixture.h"
namespace marbls::test {
struct PatternHost {
    OwnedWave file;
    std::unique_ptr<Vst3Harness> host;
    std::shared_ptr<plugin::PluginSession> service;
    Steinberg::Vst::ProcessContext transport;
    unsigned rate;
    std::uint64_t position{};
    explicit PatternHost(unsigned sampleRate=48000):rate(sampleRate){
        auto* factory=GetPluginFactory();host=std::make_unique<Vst3Harness>(*factory,processorClass());factory->release();service=session(host->component());import(service,file.path);
        host->prepare(rate,65536,Steinberg::Vst::kSample64);process(0,false);
    }
    void process(unsigned frames,bool playing=true){transport=context(position,rate,playing);host->data().processContext=&transport;
        REQUIRE(host->process(frames)==Steinberg::kResultOk);if(playing)position+=frames;}
    state::PatchState save(){return saved(*host);}
    void edit(plugin::ParamId id,double value){REQUIRE(service->edit(id,value).status==state::AcceptStatus::Accepted);process(0,false);}
};
inline state::GeneratorArchive rebased(const state::GeneratorArchive& archive){
    control::EngineSnapshot snapshot;snapshot.size=archive.size;std::copy_n(archive.bytes.begin(),archive.size,snapshot.bytes.begin());
    control::MarblesEngine engine;REQUIRE(engine.restore(snapshot));engine.invalidateHostPhase();return coreArchive(engine);
}
}
