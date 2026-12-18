// SPDX-License-Identifier: AGPL-3.0-only
#include "AssetFixture.h"
#include "state/SnapshotBroker.h"
#include "TestHarness.h"
#include <thread>
using namespace marbls;
int main() {
    int result=0;
    result |= test::run("worker/audio ownership publication and retirement", [] {
        plugin::InstanceServices service(8*test::MiB);
        std::atomic<std::uint64_t> ready{0}, completed{0};
        std::atomic<bool> failed{false}, done{false};
        std::jthread worker([&](std::stop_token stop) {
            if(!service.bindWorker()) {failed=true;done=true;return;}
            for(unsigned iteration=1;iteration<=2000 && !stop.stop_requested();++iteration) {
                auto handle=service.prepare(4,4096,test::smallAsset,nullptr);
                if(!handle) {failed=true;break;}
                ready.store((handle->epoch<<1)|handle->slot,std::memory_order_release);
                while(completed.load(std::memory_order_acquire)<iteration && !stop.stop_requested()) std::this_thread::yield();
                if(stop.stop_requested()) break;
                if(service.reclaim()!=1 || service.assetCount()!=0) {failed=true;break;}
            }
            done.store(true,std::memory_order_release);
        });
        std::uint64_t prior=0;unsigned observed=0;
        while(!done.load(std::memory_order_acquire)) {
            const auto packed=ready.load(std::memory_order_acquire);
            if(!packed || packed==prior) {std::this_thread::yield();continue;}
            sample::Generation handle{std::uint8_t(packed&1),packed>>1};
            REQUIRE(service.activate(handle));auto* asset=service.borrow(handle);REQUIRE(asset);
            REQUIRE(std::get<sample::IntegerPlanes>(asset->pcm)[0][0]==123456789);
            REQUIRE(service.retire(handle));REQUIRE(service.acknowledgeRetired(handle));
            prior=packed;completed.store(++observed,std::memory_order_release);
        }
        worker.join();REQUIRE(!failed && observed==2000);REQUIRE(service.accountedBytes()==8*test::MiB);
    });
    result |= test::run("SPSC mailbox visibility and ordering", [] {
        state::Mailbox<std::array<std::uint64_t,4>,32> queue;
        std::atomic<bool> producerDone{false};
        std::jthread producer([&](std::stop_token stop) {
            for(std::uint64_t i=1;i<=100000 && !stop.stop_requested();++i) {
                const std::array<std::uint64_t,4> value{i,i*3,i^0xabcdef,~i};
                // Test synchronization retries are outside any plugin callback.
                unsigned attempts=0;
                while(!queue.tryPush(value) && !stop.stop_requested()) {
                    if(++attempts==1000000) {producerDone=true;return;}
                    std::this_thread::yield();
                }
            }
            producerDone.store(true,std::memory_order_release);
        });
        std::uint64_t next=1;std::array<std::uint64_t,4> value;bool seenDone=false;
        while(next<=100000) {
            if(queue.tryPop(value)) {
                REQUIRE(value==(std::array<std::uint64_t,4>{next,next*3,next^0xabcdef,~next}));++next;
            } else if(producerDone.load(std::memory_order_acquire)) {
                // The first empty observation can precede the final publication.
                // Acquire completion, then make one more queue observation.
                if(seenDone) break;
                seenDone=true;
            }
            else std::this_thread::yield();
        }
        producer.request_stop();producer.join();REQUIRE(next==100001);
    });
    result |= test::run("shared journal ownership across coordinator and audio", [] {
        state::IntentJournal journal(4096);
        std::atomic<std::uint64_t> applied{0};std::atomic<bool> bad{false};
        std::jthread audio([&](std::stop_token stop) {
            std::uint64_t next=1;state::Command command;
            while(next<=100000 && !stop.stop_requested()) {
                if(!journal.consume(command)) {std::this_thread::yield();continue;}
                if(command.revision!=next || command.parameter!=0x100 || command.value!=double(next%121)-60) {bad=true;return;}
                applied.store(next++,std::memory_order_release);
            }
        });
        std::uint64_t acknowledged=0;
        auto acknowledge=[&] {
            const auto current=applied.load(std::memory_order_acquire);
            if(current>acknowledged) {REQUIRE(journal.acknowledge(current));acknowledged=current;}
        };
        for(std::uint64_t revision=1;revision<=100000;++revision) {
            state::Command command;command.parameter=0x100;command.value=double(revision%121)-60;
            while(!journal.accept(command,64)) {REQUIRE(!bad);acknowledge();std::this_thread::yield();}
        }
        while(applied.load(std::memory_order_acquire)<100000) {REQUIRE(!bad);std::this_thread::yield();}
        acknowledge();audio.join();REQUIRE(!bad && journal.count()==0 && journal.saveBytes()==4096);
    });
    return result;
}
