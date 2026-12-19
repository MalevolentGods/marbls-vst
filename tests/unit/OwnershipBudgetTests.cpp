// SPDX-License-Identifier: AGPL-3.0-only
#include "AssetFixture.h"
#ifdef __APPLE__
#include "plugin/PcmResidency.h"
namespace {
struct TestPages {
    static constexpr std::size_t size(){return 16384;}
    static inline unsigned calls{},unlocks{},failAt{};
    static inline bool aligned=true;
    static bool lock(const void* p,std::size_t bytes){
        aligned &= std::uintptr_t(p)%size()==0 && bytes%size()==0 && bytes>0;
        return ++calls!=failAt;
    }
    static void unlock(const void*,std::size_t){++unlocks;}
};
}
#endif
#include "state/SnapshotBroker.h"
#include "TestHarness.h"
#include <thread>
using namespace marbls;
template<std::size_t N> void queueBoundary() {
    state::Mailbox<std::uint64_t,N> queue;
    for(unsigned cycle=0;cycle<3;++cycle) {
        for(unsigned i=0;i<N;++i) REQUIRE(queue.tryPush(i+cycle*N));
        REQUIRE(!queue.tryPush(99999));
        for(unsigned i=0;i<N;++i) {std::uint64_t value=0;REQUIRE(queue.tryPop(value));REQUIRE(value==i+cycle*N);}
        std::uint64_t value=123;REQUIRE(!queue.tryPop(value));REQUIRE(value==123);
    }
}
int main() {
    int result=0;
#ifdef __APPLE__
    result |= test::run("PCM residency is bounded, rolls back a refused plane and releases on retirement", [] {
        sample::Pcm pcm=sample::IntegerPlanes{};
        auto& planes=std::get<sample::IntegerPlanes>(pcm);
        using Reservation=plugin::PcmResidency<TestPages>;
        Reservation pages;
        planes[0].resize(10);
        REQUIRE(!pages.acquire(pcm) && !TestPages::calls);
        for(auto& plane:planes)plane.resize(2*test::MiB);
        TestPages::failAt=2;
        REQUIRE(!pages.acquire(pcm) && TestPages::calls==2 && TestPages::unlocks==1);
        {
            std::array<Reservation,4> full;
            for(auto& slot:full)REQUIRE(slot.acquire(pcm));
            REQUIRE(!pages.acquire(pcm) && TestPages::calls==10);
            full[0].release();
            REQUIRE(pages.acquire(pcm) && !pages.acquire(pcm));
        }
        pages.release();
        REQUIRE(TestPages::aligned && TestPages::unlocks==11);
        planes[0].resize(3*test::MiB);
        REQUIRE(!pages.acquire(pcm) && TestPages::calls==12);
    });
#endif
    result |= test::run("two generations leases and ABA", [] {
        plugin::InstanceServices service(8*test::MiB);REQUIRE(service.bindWorker());
        auto a=service.prepare(4,4096,test::smallAsset,nullptr);REQUIRE(a);
        REQUIRE(service.activate(*a));const auto* original=service.borrow(*a);REQUIRE(original && original->valid());
        REQUIRE(service.acquireLease(*a));
        auto b=service.prepare(4,4096,test::smallAsset,nullptr);REQUIRE(b);
        REQUIRE(service.activate(*b));REQUIRE(service.retire(*a));
        REQUIRE(!service.prepare(4,4096,test::smallAsset,nullptr));REQUIRE(service.assetCount()==2);
        REQUIRE(service.reclaim()==0);REQUIRE(service.borrow(*a)==original);
        REQUIRE(service.acknowledgeRetired(*a));REQUIRE(service.reclaim()==0); // Lease still owns old data.
        REQUIRE(service.releaseLease(*a));REQUIRE(service.reclaim()==1);
        auto c=service.prepare(4,4096,test::smallAsset,nullptr);REQUIRE(c && c->slot==a->slot && c->epoch>a->epoch);
        REQUIRE(!service.activate(*a) && !service.acquireLease(*a) && !service.acknowledgeRetired(*a));
        REQUIRE(service.borrow(*a)==nullptr);REQUIRE(service.borrow(*b));
        REQUIRE(service.cancelReady(*c));REQUIRE(service.reclaim()==1);
        REQUIRE(service.retire(*b));REQUIRE(service.acknowledgeRetired(*b));REQUIRE(service.reclaim()==1);
        REQUIRE(service.assetCount()==0 && service.accountedBytes()==8*test::MiB);
    });
    result |= test::run("steady replacement and decoded byte reservations", [] {
        plugin::MemoryBudget budget;
        REQUIRE(!budget.reserve(768*test::MiB+1,false) && budget.used()==0);
        REQUIRE(budget.reserve(768*test::MiB,false));
        REQUIRE(!budget.reserve(1,false));
        REQUIRE(budget.reserve(768*test::MiB,true));
        REQUIRE(!budget.reserve(1,true) && budget.used()==1536*test::MiB);
        REQUIRE(!budget.release(1536*test::MiB+1));
        REQUIRE(budget.release(768*test::MiB) && budget.used()==768*test::MiB);
        plugin::InstanceServices service(256*test::MiB);REQUIRE(service.bindWorker());
        std::atomic<int> calls{0};
        REQUIRE(!service.prepare(512*test::MiB,512*test::MiB+1,test::smallAsset,&calls));
        REQUIRE(calls==0 && service.assetCount()==0);
        auto a=service.prepare(512*test::MiB,512*test::MiB,test::smallAsset,&calls);REQUIRE(a);REQUIRE(service.activate(*a));
        REQUIRE(service.accountedBytes()==768*test::MiB);
        REQUIRE(!service.prepare(512*test::MiB,768*test::MiB+1,test::smallAsset,&calls));REQUIRE(calls==1);
        REQUIRE(!service.prepare(512*test::MiB+1,768*test::MiB,test::smallAsset,&calls));REQUIRE(calls==1);
        // Each surviving asset plus fixed storage must also fit steady state.
        REQUIRE(!service.prepare(512*test::MiB,512*test::MiB+1,test::smallAsset,&calls));
        auto b=service.prepare(512*test::MiB,512*test::MiB,test::smallAsset,&calls);REQUIRE(b);
        REQUIRE(service.accountedBytes()==1280*test::MiB && calls==2);
        REQUIRE(service.cancelReady(*b));REQUIRE(service.reclaim()==1);
        REQUIRE(service.retire(*a));REQUIRE(service.acknowledgeRetired(*a));REQUIRE(service.reclaim()==1);
    });
    result |= test::run("allocation failure and foreign-thread reclamation", [] {
        plugin::InstanceServices service(8*test::MiB);REQUIRE(service.bindWorker());
        auto a=service.prepare(4,4096,test::smallAsset,nullptr);REQUIRE(a && service.activate(*a));
        const auto* original=service.borrow(*a);const auto bytes=service.accountedBytes();
        REQUIRE(!service.prepare(4,4096,test::failedAllocation,nullptr));
        REQUIRE(service.borrow(*a)==original && service.accountedBytes()==bytes && service.assetCount()==1);
        REQUIRE(!service.prepare(4,1,test::smallAsset,nullptr));
        REQUIRE(service.retire(*a));REQUIRE(service.acknowledgeRetired(*a));
        std::atomic<bool> rejected{false};
        std::thread foreign([&] {rejected=service.reclaim()==0 && !service.bindWorker();});foreign.join();
        REQUIRE(rejected && service.assetCount()==1);REQUIRE(service.reclaim()==1);
    });
    result |= test::run("in-flight allocation reservations are observable", [] {
        plugin::InstanceServices service(8*test::MiB);REQUIRE(service.bindWorker());
        struct Probe {plugin::InstanceServices* service;bool observed=false;} probe{&service};
        auto builder=[](void* context)->std::unique_ptr<const sample::SampleAsset> {
            auto& p=*static_cast<Probe*>(context);
            p.observed=p.service->accountedBytes()==8*test::MiB+4096;
            return test::smallAsset();
        };
        auto handle=service.prepare(4,4096,builder,&probe);REQUIRE(handle);
        REQUIRE(service.cancelReady(*handle));REQUIRE(service.reclaim()==1);
        REQUIRE(probe.observed);REQUIRE(service.accountedBytes()==8*test::MiB);
    });
    result |= test::run("bounded bridge and event queues", [] {
        REQUIRE(state::bridgeCapacity+state::commandCapacity+state::eventCapacity==1024);
        queueBoundary<state::bridgeCapacity>();queueBoundary<state::eventCapacity>();
    });
    result |= test::run("one command-journal pool and serialized byte reservation", [] {
        state::IntentJournal journal(state::maxSaveBytes-32*64);
        state::Command command;command.parameter=0x100;
        for(unsigned i=1;i<=32;++i) REQUIRE(journal.accept(command,64)==i);
        REQUIRE(journal.count()==32 && journal.saveBytes()==state::maxSaveBytes);
        REQUIRE(!journal.accept(command,64));
        REQUIRE(!journal.acknowledge(1)); // Audio has not applied it.
        for(unsigned i=1;i<=3;++i) {state::Command applied;REQUIRE(journal.consume(applied));REQUIRE(applied.revision==i);}
        REQUIRE(journal.count()==32 && !journal.accept(command,64)); // Journal owns consumed entries until mirrored.
        REQUIRE(journal.acknowledge(3));REQUIRE(journal.count()==29);
        REQUIRE(!journal.acknowledge(3));REQUIRE(journal.saveBytes()==state::maxSaveBytes-3*64);
        state::IntentJournal bytes(state::maxSaveBytes-64);
        REQUIRE(bytes.accept(command,64));REQUIRE(!bytes.accept(command,64));REQUIRE(bytes.count()==1);
    });
    result |= test::run("unaccepted coalescing and non-droppable safety", [] {
        state::IntentJournal journal(1024);state::Command command;command.parameter=0x100;
        for(unsigned i=0;i<32;++i) REQUIRE(journal.accept(command,64));
        for(unsigned i=0;i<=100;++i) REQUIRE(journal.stageContinuous(0x103,i/100.));
        REQUIRE(!journal.acceptStaged(64));
        state::Command consumed;REQUIRE(journal.consume(consumed));REQUIRE(journal.acknowledge(consumed.revision));
        REQUIRE(journal.acceptStaged(64)==33);
        for(unsigned i=0;i<32;++i) REQUIRE(journal.consume(consumed));
        REQUIRE(consumed.revision==33 && consumed.parameter==0x103 && consumed.value==1);
        state::SafetyLatches safety;
        for(unsigned i=0;i<1024;++i) {safety.request(state::Stop);safety.request(state::Bypass);safety.request(state::Panic);}
        REQUIRE(safety.requestReset({1,123}));
        REQUIRE(safety.take()==(state::Stop|state::Bypass|state::Panic));REQUIRE(safety.take()==0);
        REQUIRE(safety.takeReset()==(sample::Generation{1,123}));REQUIRE(!safety.takeReset());
    });
    return result;
}
