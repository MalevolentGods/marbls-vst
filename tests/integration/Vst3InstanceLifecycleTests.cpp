// SPDX-License-Identifier: AGPL-3.0-only
#include "PatternFixture.h"
#include "plugin/Vst3Processor.h"
#include "plugin/Vst3Controller.h"
#include <atomic>
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
struct Gate {
    std::atomic<bool> reached{},released{};
    sample::ImportOptions options(){sample::ImportOptions o;o.hooks.context=this;o.hooks.checkpoint=[](void* context,sample::ImportStage stage,std::uint64_t,std::uint64_t) noexcept{
        auto& g=*static_cast<Gate*>(context);if(stage!=sample::ImportStage::Decode)return;g.reached=true;
        while(!g.released.load())std::this_thread::sleep_for(std::chrono::milliseconds(1));
    };return o;}
    ~Gate(){released=true;}
};
void waitFor(const std::atomic<bool>& flag){const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(!flag.load() && std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(1));REQUIRE(flag.load());}
}
int main(){int failures=0;
    failures+=test::run("four processors isolate assets controls captured and evolving RNG",[]{
        std::array<std::unique_ptr<test::PatternHost>,4> instances;std::array<std::unique_ptr<state::PatchState>,4> before;
        for(unsigned i=0;i<4;++i){instances[i]=std::make_unique<test::PatternHost>();instances[i]->edit(0x100,12*i);instances[i]->process(512);instances[i]->process(0,false);before[i]=std::make_unique<state::PatchState>(instances[i]->save());}
        REQUIRE(instances[0]->service->newPattern().status==state::AcceptStatus::Accepted);instances[0]->process(0,false);instances[0]->edit(0x100,-12);
        test::OwnedWave replacement(2048,4096);test::import(instances[0]->service,replacement.path);instances[0]->process(0,false);
        for(unsigned i=1;i<4;++i){REQUIRE(instances[i]->save()==*before[i]);REQUIRE(instances[i]->service!=instances[0]->service);}
        REQUIRE(instances[0]->save().sample!=before[0]->sample);
    });
    failures+=test::run("controller detach and setProcessing never join an active import",[]{
        test::OwnedWave file;Gate gate;auto processor=owned(new plugin::Vst3Processor(gate.options()));
        auto host=std::make_unique<test::Vst3Harness>(static_cast<IComponent*>(processor));auto service=processor->session();host->prepare(48000,64,kSample64);
        HostApplication app;auto controller=owned(new plugin::Vst3Controller);REQUIRE(controller->initialize(&app)==kResultOk);
        auto* connection=static_cast<IConnectionPoint*>(processor.get());REQUIRE(connection->connect(controller)==kResultOk && controller->connect(connection)==kResultOk);
        REQUIRE(service->requestImport(file.path)>0);
        // Release on all test exits, before the processor/service destructors.
        struct Release{Gate& gate;~Release(){gate.released=true;}} release{gate};waitFor(gate.reached);
        REQUIRE(controller->disconnect(connection)==kResultOk && connection->disconnect(controller)==kResultOk);REQUIRE(controller->terminate()==kResultOk);controller=nullptr;
        std::atomic<bool> done=false;bool okay=false;test::resetGuards();
        std::thread audio([&]{test::RealtimeScope guard;okay=processor->setProcessing(false)==kResultOk;done=true;});
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
        while(!done.load() && std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        const bool bounded=done.load();gate.released=true;audio.join();REQUIRE(bounded && okay && test::guardCounts().clean());
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(5);
        while(service->importStatus().stage!=sample::ImportStage::Ready && std::chrono::steady_clock::now()<until)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        REQUIRE(service->importStatus().stage==sample::ImportStage::Ready);host.reset();processor=nullptr;
        REQUIRE(service->assetCount()==0 && service->requestImport(file.path)==0);
    });
    return failures?1:0;
}
