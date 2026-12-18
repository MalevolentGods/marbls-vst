// SPDX-License-Identifier: AGPL-3.0-only
#include "TestHarness.h"
#include "RealtimeGuards.h"
#include "Vst3Harness.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "pluginterfaces/vst/vstspeaker.h"
#include <cstdlib>
#include <pthread.h>
#include <sys/socket.h>
#include <unistd.h>
#include <thread>
#include <atomic>
using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace marbls::test;
using namespace marbls::plugin;
namespace {
void* volatile escaped{};
void allocateAndFree() {
#if !MARBLS_SYSTEM_INTERPOSITION
    forbidden(Forbidden::Allocate); forbidden(Forbidden::Free);
#endif
    auto* p=new char[37]; escaped=p; delete[] p; escaped=nullptr;
}
std::uint64_t fakeTick{};
std::uint64_t clockTick() noexcept { return fakeTick; }
class GuardProbe final : public AudioEffect {
public:
    bool violate{}, lifecycleViolation{};
    pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
    ~GuardProbe() override { pthread_mutex_destroy(&mutex); }
    tresult PLUGIN_API initialize(FUnknown* context) override {
        auto r=AudioEffect::initialize(context); if(r==kResultOk) addAudioOutput(STR16("Probe"),SpeakerArr::kStereo); return r;
    }
    tresult PLUGIN_API setProcessing(TBool) override {
        if(lifecycleViolation) allocateAndFree(); fakeTick+=7; return kResultOk;
    }
    tresult PLUGIN_API process(ProcessData&) override {
        fakeTick+=123;
        if(violate) {
#if !MARBLS_SYSTEM_INTERPOSITION
            forbidden(Forbidden::Lock); forbidden(Forbidden::File);
            forbidden(Forbidden::Network); forbidden(Forbidden::Wait);
#endif
            allocateAndFree();
            pthread_mutex_lock(&mutex); pthread_mutex_unlock(&mutex);
            char c{}; (void)::read(-1,&c,1); // No user file/network is accessed.
            (void)::socket(-1,SOCK_STREAM,0);
            timespec zero{}; (void)::nanosleep(&zero,nullptr);
            forbidden(Forbidden::UI);
        }
        return kResultOk;
    }
};
}
int main() {
#if !MARBLS_SYSTEM_INTERPOSITION
    std::cout << "MODE sanitizer: explicit hooks only; no system API interception claim\n";
#else
    std::cout << "MODE instrumented: actual Darwin API interposition enabled\n";
#endif
    int failures=0;
    failures+=run("whole SDK process detects allocation free lock file network UI", [] {
        auto probe=owned(new GuardProbe); Vst3Harness host(probe);
        host.prepare(48000,128,kSample32); RuntimeDiagnostics timing({1,1});
        BoundaryProbe hooks{&timing,clockTick,true}; host.setProbe(&hooks);
        resetGuards(); probe->violate=true; REQUIRE(host.process(128)==kResultOk);
        auto counts=guardCounts();
        for(auto kind:{Forbidden::Allocate,Forbidden::Free,Forbidden::Lock,Forbidden::Wait,Forbidden::File,Forbidden::Network,Forbidden::UI})
            REQUIRE(counts.count(kind)>0);
        REQUIRE(counts.entries==1 && counts.exits==1 && !counts.clean());
        TimingSample sample; REQUIRE(timing.drain(sample)); REQUIRE(sample.ticks==123 && sample.frames==128);
        host.setProbe(nullptr);
    });
    failures+=run("setProcessing entry and exit are instrumented", [] {
        auto probe=owned(new GuardProbe); Vst3Harness host(probe);
        RuntimeDiagnostics timing({1,1}); BoundaryProbe hooks{&timing,clockTick,true}; host.setProbe(&hooks);
        resetGuards(); probe->lifecycleViolation=true;
        host.prepare(48000,128,kSample32); host.stop();
        auto counts=guardCounts(); REQUIRE(counts.entries==2 && counts.exits==2);
        REQUIRE(counts.count(Forbidden::Allocate)>=2 && counts.count(Forbidden::Free)>=2);
        TimingSample sample; unsigned n=0;
        while(timing.drain(sample)) { REQUIRE(sample.kind==EntryKind::SetProcessing && sample.ticks==7); ++n; }
        REQUIRE(n==2); host.setProbe(nullptr);
    });
    failures+=run("clean SDK entries and independent worker allocations", [] {
        auto probe=owned(new GuardProbe); Vst3Harness host(probe); host.prepare(48000,128,kSample32);
        RuntimeDiagnostics timing({1,1}); BoundaryProbe hooks{&timing,clockTick,true}; host.setProbe(&hooks);
        resetGuards();
        std::thread worker([] { for(int i=0;i<1000;++i) allocateAndFree(); });
        for(int i=0;i<1000;++i) REQUIRE(host.process(128)==kResultOk);
        worker.join();
        auto counts=guardCounts(); REQUIRE(counts.entries==1000 && counts.exits==1000 && counts.clean());
        TimingAssessment assessment(timing.timebase()); TimingSample sample;
        while(timing.drain(sample)) assessment.observe(sample);
        REQUIRE(assessment.complete(timing.stats())); host.setProbe(nullptr);
    });
    failures+=run("nested guards retain outer ownership", [] {
        resetGuards();
        { RealtimeScope outer; { RealtimeScope inner; forbidden(Forbidden::Wait); }
          forbidden(Forbidden::Wait); }
        forbidden(Forbidden::Wait);
        auto counts=guardCounts(); REQUIRE(counts.count(Forbidden::Wait)==2);
        REQUIRE(counts.entries==2 && counts.exits==2 && !counts.clean());
    });
    failures+=run("guard registry exhaustion invalidates the run", [] {
        resetGuards(); std::atomic<unsigned> entered{}; std::atomic<bool> release{};
        std::array<std::thread,17> workers;
        for(auto& t:workers) t=std::thread([&] {
            RealtimeScope scope; entered.fetch_add(1,std::memory_order_release);
            while(!release.load(std::memory_order_acquire)) {} // Test-controlled rendezvous only.
        });
        while(entered.load(std::memory_order_acquire)!=17) std::this_thread::yield();
        auto before=guardCounts(); release.store(true,std::memory_order_release);
        for(auto& t:workers) t.join();
        auto after=guardCounts(); REQUIRE(before.unavailable==1);
        REQUIRE(after.entries==17 && after.exits==17 && !after.clean());
    });
    return failures?1:0;
}
