// SPDX-License-Identifier: AGPL-3.0-only
// Fixed four-file SDK fixture for NativeImportBatchTests.py. Never linked into the VST3.
#include "PluginFixture.h"
#include <iomanip>

using namespace marbls;

int main(int argc,char** argv){
    if(argc!=9)return 2;
    using Clock=std::chrono::steady_clock;
    using Stage=sample::ImportStage;
    test::Vst3Harness host(*GetPluginFactory(),test::processorClass());
    host.prepare(48000,128,Steinberg::Vst::kSample32);
    auto context=test::context(0,48000,false);
    host.data().processContext=&context;
    auto service=test::session(host.component());
    auto waitReady=[&](std::uint64_t id){
        REQUIRE(id);
        const auto deadline=Clock::now()+std::chrono::seconds(5);
        for(;;){
            const auto status=service->importStatus();
            REQUIRE(status.request==id);
            if(status.stage==Stage::Ready)return;
            REQUIRE(status.stage<Stage::Ready && Clock::now()<deadline);
            REQUIRE(host.process(128)==Steinberg::kResultOk);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    };
    for(int i=1;i<argc;i+=2){
        const auto start=Clock::now();
        const auto id=service->requestImport(argv[i]);
        const auto acknowledged=Clock::now();
        waitReady(id);
        const auto ready=Clock::now();
        const auto preview=service->preview();
        REQUIRE(preview.request==id);
        REQUIRE(host.process(128)==Steinberg::kResultOk);
        waitReady(service->requestMedia(sample::MediaOperation::SavePortable,argv[i+1]));
        auto ns=[&](auto end){return std::chrono::duration_cast<std::chrono::nanoseconds>(end-start).count();};
        std::cout << R"({"request_acknowledgement_nanoseconds":)" << ns(acknowledged)
                  << R"(,"request_to_observed_terminal_nanoseconds":)" << ns(ready)
                  << R"(,"frames":)" << preview.identity.frames << R"(,"rate":)" << preview.identity.rate
                  << R"(,"channels":)" << unsigned(preview.identity.layout)
                  << R"(,"source_channels":)" << unsigned(preview.provenance.originalChannels)
                  << R"(,"source_sha256":")" << std::hex << std::setfill('0');
        for(auto byte:preview.provenance.originalFile)std::cout << std::setw(2) << unsigned(byte);
        std::cout << std::dec << "\"}\n";
    }
    host.stop();
}
