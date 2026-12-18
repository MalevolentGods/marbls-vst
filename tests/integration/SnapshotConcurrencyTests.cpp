// SPDX-License-Identifier: AGPL-3.0-only
#include "StateFixture.h"
#include "control/ClockBridge.h"
#include "state/StateCoordinator.h"
#include <atomic>
#include <thread>
using namespace marbls;
int main() {
    int result=0;
    result |= test::run("snapshot slots never expose a partially written value", [] {
        struct Packet {std::uint64_t sequence=0;std::array<std::uint64_t,512> values{};};
        state::SnapshotSlots<Packet> slots;std::atomic<bool> done{false};
        std::jthread writer([&](std::stop_token stop) {
            for(std::uint64_t i=1;i<=10000 && !stop.stop_requested();++i) {
                Packet packet;packet.sequence=i;packet.values.fill(i^0xabcdef);
                unsigned attempts=0;
                while(!slots.publish(packet) && !stop.stop_requested()) {
                    if(++attempts==1000000) {done=true;return;}
                    std::this_thread::yield();
                }
            }
            done.store(true,std::memory_order_release);
        });
        std::uint64_t observed=0,maximum=0;
        bool sawDone=false;
        for(;;) {
            if(auto read=slots.acquireLatest()) {
                maximum=std::max(maximum,read->value->sequence);
                for(auto value:read->value->values)REQUIRE(value==(read->value->sequence^0xabcdef));
                ++observed;REQUIRE(slots.release(read->handle));
            } else if(done.load(std::memory_order_acquire)) {if(sawDone)break;sawDone=true;}
            else std::this_thread::yield();
        }
        writer.request_stop();writer.join();REQUIRE(observed>0 && maximum==10000);
    });
    result |= test::run("native engine pairs stay coherent while saves hold snapshot slots", [] {
        auto initial=test::savedPatch();
        state::StateCoordinator coordinator(initial);
        control::ClockBridge bridges[2];
        std::array<state::GeneratorArchive,2> working,restart;
        for(unsigned i=0;i<2;++i){
            auto& bridge=bridges[i];
            REQUIRE(bridge.prepare(48000,11+i));
            bridge.start();
            control::HostControlSample input;
            input.beatsPerSample=2./48000;
            for(unsigned j=0;j<7;++j)REQUIRE(bridge.advance(input));
            REQUIRE(bridge.captureRestart());
            bridge.saveEngine(restart[i]);
            for(unsigned j=0;j<128+i;++j)REQUIRE(bridge.advance(input));
            bridge.saveEngine(working[i]);
        }
        std::atomic<bool> bad{false};
        auto patch=initial;
        patch.working.bridge=bridges[0].clock();
        REQUIRE(coordinator.publishCompleted(patch,&bridges[0]));
        REQUIRE(coordinator.refresh());
        std::jthread audio([&](std::stop_token stop){
            for(unsigned n=0;n<5000 && !stop.stop_requested();++n){
                auto& bridge=bridges[n%2];
                patch.working.bridge=bridge.clock();
                if(!coordinator.publishCompleted(patch,&bridge)){bad=true;return;}
            }
        });
        auto check=[&]{
            state::PatchState saved;
            REQUIRE(coordinator.saveValues(saved));
            const auto i=saved.working.bridge.hostSample-135;
            REQUIRE(i<2);
            REQUIRE(saved.working.engine==working[i] && saved.captured.restart==restart[i]);
        };
        for(unsigned i=0;i<100;++i)check();
        audio.join();
        REQUIRE(!bad);
        state::PatchState final;
        REQUIRE(coordinator.saveValues(final));
        REQUIRE(final.working.engine==working[1] && final.captured.restart==restart[1]);
    });
    result |= test::run("concurrent edits saves and audio acknowledgements stay coherent", [] {
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);
        std::atomic<bool> done{false},bad{false};
        std::jthread audio([&](std::stop_token stop) {
            auto runtime=initial;
            while(!stop.stop_requested()) {
                state::AudioCommand command;
                if(coordinator.takeAudioCommand(command)) {
                    if(command.target)runtime=*command.target;
                    else if(!plugin::setParameter(runtime.controls,command.command.parameter,command.command.value)) {bad=true;break;}
                    runtime.acceptedRevision=runtime.completedRevision=runtime.working.completedRevision=command.command.revision;
                    runtime.working.bridge.nativeTick=command.command.revision*5;
                    if(!coordinator.releaseAudioCommand(command)) {bad=true;break;}
                    coordinator.publishCompleted(runtime); // Unread complete states coalesce; audio never waits for a reader.
                } else {coordinator.publishCompleted(runtime);std::this_thread::yield();}
            }
        });
        std::jthread saver([&](std::stop_token stop) {
            while(!done.load(std::memory_order_acquire) && !stop.stop_requested()) {
                state::PatchState saved;
                if(!coordinator.saveValues(saved) || !state::validPatchValues(saved) || saved.pendingIntentCount>32 || saved.completedRevision>saved.acceptedRevision) {bad=true;return;}
                if(saved.working.bridge.nativeTick!=2000 && saved.working.bridge.nativeTick%5!=0) {bad=true;return;}
                std::this_thread::yield();
            }
        });
        for(unsigned i=0;i<1000;++i) {
            for(;;) {
                REQUIRE(!bad);
                auto accepted=coordinator.edit(0x100,double(i%121)-60);
                if(accepted.status==state::AcceptStatus::Accepted)break;
                REQUIRE(accepted.status==state::AcceptStatus::Busy);coordinator.refresh();std::this_thread::yield();
            }
        }
        done=true;saver.request_stop();saver.join();audio.request_stop();audio.join();
        REQUIRE(!bad);state::PatchState saved;REQUIRE(coordinator.saveValues(saved));REQUIRE(saved.acceptedRevision==1007);
        REQUIRE(saved.controls.values[plugin::parameterIndex(0x100).value()]==double(999%121)-60);
    });
    result |= test::run("reserved Reset publication remains coherent during concurrent consumption and saves", [] {
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);std::atomic<bool> bad{false};
        std::atomic<std::uint64_t> observed{0};
        std::jthread audio([&](std::stop_token stop){auto runtime=initial;
            while(!stop.stop_requested()){
                state::AudioCommand reset;
                if(coordinator.takeSafetyReset(reset)){
                    if(!reset.target){std::this_thread::yield();continue;}
                    if(reset.target->acceptedRevision!=reset.command.revision || reset.target->controls!=initial.captured.controls){bad=true;break;}
                    runtime=*reset.target;observed.store(reset.command.revision,std::memory_order_release);
                    if(!coordinator.releaseAudioCommand(reset)){bad=true;break;}
                }
                state::AudioCommand item;
                while(coordinator.takeAudioCommand(item)){
                    if(item.command.revision>runtime.supersededRevision){
                        if(!plugin::setParameter(runtime.controls,item.command.parameter,item.command.value)){bad=true;break;}
                        runtime.acceptedRevision=runtime.completedRevision=runtime.working.completedRevision=item.command.revision;
                    }
                    if(!coordinator.releaseAudioCommand(item)){bad=true;break;}
                }
                coordinator.publishCompleted(runtime);std::this_thread::yield();
            }
        });
        std::uint64_t latest=0;
        for(unsigned i=0;i<300;++i){
            coordinator.edit(0x100,double(i%121)-60);auto reset=coordinator.resetToCapture();REQUIRE(reset.status==state::AcceptStatus::Accepted);latest=reset.revision;
            state::PatchState saved;REQUIRE(coordinator.saveValues(saved) && state::validPatchValues(saved));REQUIRE(saved.controls==initial.captured.controls);REQUIRE(!bad);
        }
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while(observed.load(std::memory_order_acquire)<latest && !bad && std::chrono::steady_clock::now()<until)std::this_thread::yield();
        audio.request_stop();audio.join();REQUIRE(!bad && observed.load()==latest);
    });
    result |= test::run("transactional core replacement and worker reclamation remain coherent during audio and saves", [] {
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);std::atomic<bool> bad{false};std::atomic<unsigned> observed{0};
        std::jthread audio([&](std::stop_token stop){auto runtime=initial;
            while(!stop.stop_requested()){
                state::AudioRestoration loaded;
                if(coordinator.takeRestoration(loaded)){
                    runtime=*loaded.patch;
                    if(!loaded.workingEngine || !loaded.restartEngine || !state::validPatchValues(runtime)){bad=true;break;}
                    observed.fetch_add(1,std::memory_order_release);
                }
                coordinator.publishCompleted(runtime);std::this_thread::yield();
            }
        });
        std::jthread saver([&](std::stop_token stop){while(!stop.stop_requested()){
            state::PatchState saved;if(!coordinator.saveValues(saved) || !state::validPatchValues(saved)){bad=true;break;}std::this_thread::yield();
        }});
        for(unsigned i=0;i<40;++i){
            auto loaded=initial;REQUIRE(plugin::setParameter(loaded.controls,0x100,double(i)));
            std::optional<state::SnapshotHandle> ticket;const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(10);
            while(!ticket && !bad && std::chrono::steady_clock::now()<until){
                coordinator.reclaimRestorations(nullptr,nullptr);ticket=coordinator.stageRestoration(loaded);if(!ticket)std::this_thread::yield();
            }
            REQUIRE(ticket && coordinator.commitRestoration(*ticket,{}));
            state::PatchState saved;REQUIRE(coordinator.saveValues(saved) && saved.controls==loaded.controls);
        }
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while(observed.load(std::memory_order_acquire)<40 && !bad && std::chrono::steady_clock::now()<until)std::this_thread::yield();
        saver.request_stop();saver.join();audio.request_stop();audio.join();REQUIRE(!bad && observed.load()==40);
    });
    return result;
}
