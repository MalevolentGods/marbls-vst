// SPDX-License-Identifier: AGPL-3.0-only
#include "InstanceServices.h"
#ifdef __APPLE__
#include "PcmResidency.h"
#endif
#include <atomic>
#include <cmath>
#include <limits>
#include <mutex>
#include <thread>
namespace marbls::sample {
bool SampleAsset::valid() const noexcept {
    if(!state::validSample(identity) || waveform.size()>16ull*1024*1024/sizeof(WavePoint)) return false;
    const auto channels=static_cast<unsigned>(identity.layout);
    const bool validPcm=std::visit([&](const auto& planes) {
        for(unsigned channel=0;channel<2;++channel) {
            if(planes[channel].size()!=(channel<channels ? identity.frames : 0)) return false;
            using Value=typename std::decay_t<decltype(planes[channel])>::value_type;
            if constexpr(std::is_floating_point_v<Value>)
                for(auto value:planes[channel]) if(!std::isfinite(value)) return false;
        }
        return true;
    },pcm);
    if(!validPcm) return false;
    for(auto point:waveform)
        if(!std::isfinite(point.minimum) || !std::isfinite(point.maximum) || point.minimum>point.maximum) return false;
    return true;
}
std::uint64_t SampleAsset::allocatedBytes() const noexcept {
    std::uint64_t bytes=sizeof(SampleAsset);
    bool overflow=false;
    auto add=[&](std::uint64_t count,std::uint64_t unit) {
        if(count>(std::numeric_limits<std::uint64_t>::max()-bytes)/unit) overflow=true;
        else bytes+=count*unit;
    };
    std::visit([&](const auto& planes) {for(const auto& plane:planes) add(plane.capacity(),4);},pcm);
    add(waveform.capacity(),sizeof(WavePoint));
    return overflow ? std::numeric_limits<std::uint64_t>::max() : bytes;
}
}
namespace marbls::plugin {
namespace {
enum Phase : std::uint64_t { Free=0, Building=1, Ready=2, Active=3, Retiring=4 };
constexpr std::uint64_t maxEpoch=std::numeric_limits<std::uint64_t>::max()>>3;
constexpr std::uint64_t stamp(sample::Generation h,Phase phase) {return (h.epoch<<3)|phase;}
bool validHandle(sample::Generation h) {return bool(h) && h.epoch<=maxEpoch;}
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
}
struct InstanceServices::Impl {
    struct Slot {
        std::atomic<std::uint64_t> ownership{0}, retiredAck{0};
        std::unique_ptr<const sample::SampleAsset> asset;
#ifdef __APPLE__
        PcmResidency<> residency;
#endif
        std::uint64_t reservation=0;
        unsigned leases=0; // Worker-only; audio never touches a reference count.
    };
    std::array<Slot,2> slots;
    std::mutex binding;
    std::thread::id worker;
    std::atomic<bool> bound{false};
    MemoryBudget budget;
    std::uint64_t fixedBytes;
    bool validBudget=false;
    std::atomic<std::uint64_t> bytes{0};
    std::atomic<unsigned> count{0};
    explicit Impl(std::uint64_t fixed) : fixedBytes(fixed) {
        validBudget=fixed>=sizeof(Impl)+sizeof(InstanceServices) && budget.reserve(fixed,false);
        if(validBudget) bytes.store(fixed,std::memory_order_relaxed);
    }
    bool onWorker() const noexcept {
        return bound.load(std::memory_order_acquire) && worker==std::this_thread::get_id();
    }
};
InstanceServices::InstanceServices(std::uint64_t fixed) : impl(std::make_unique<Impl>(fixed)) {}
// Lifecycle owner must quiesce audio, retire/ack active generations and reclaim
// on the worker before destroying this service. No processing entry destroys it.
InstanceServices::~InstanceServices()=default;
bool InstanceServices::bindWorker() noexcept {
    std::lock_guard lock(impl->binding);
    if(impl->bound.load(std::memory_order_relaxed)) return impl->worker==std::this_thread::get_id();
    impl->worker=std::this_thread::get_id();impl->bound.store(true,std::memory_order_release);return true;
}
std::optional<InstanceServices::Generation> InstanceServices::prepare(
    std::uint64_t decoded,std::uint64_t total,Builder builder,void* context) noexcept {
    if(!impl->onWorker() || !impl->validBudget || !builder || decoded==0 || decoded>512ull*1024*1024 ||
       total<decoded || total>steadyLimit-impl->fixedBytes) return {};
    for(std::uint8_t index=0;index<2;++index) {
        auto& slot=impl->slots[index];const auto old=slot.ownership.load(std::memory_order_acquire);
        if((old&7)!=Free || (old>>3)==maxEpoch) continue;
        const Generation handle{index,(old>>3)+1};
        if(!impl->budget.reserve(total,impl->count.load(std::memory_order_relaxed)>0)) return {};
        impl->bytes.store(impl->budget.used(),std::memory_order_release);
        slot.reservation=total;slot.leases=0;
        slot.ownership.store(stamp(handle,Building),std::memory_order_release);
        try {
            auto asset=builder(context);
            if(asset && asset->valid() && asset->allocatedBytes()<=total &&
               asset->identity.frames*static_cast<unsigned>(asset->identity.layout)*4<=decoded) {
                slot.asset=std::move(asset);
#ifdef __APPLE__
                // Optional. Denied or oversized requests retain normal playback.
                slot.residency.acquire(slot.asset->pcm);
#endif
                impl->bytes.store(impl->budget.used(),std::memory_order_release);
                impl->count.fetch_add(1,std::memory_order_relaxed);
                slot.ownership.store(stamp(handle,Ready),std::memory_order_release);
                return handle;
            }
        } catch(...) { /* Worker allocation/validation failure preserves the prior generation. */ }
        impl->budget.release(total);slot.reservation=0;
        impl->bytes.store(impl->budget.used(),std::memory_order_release);
        slot.ownership.store(stamp(handle,Free),std::memory_order_release);
        return {};
    }
    return {};
}
bool InstanceServices::cancelReady(Generation h) noexcept {
    if(!impl->onWorker() || !validHandle(h)) return false;
    auto& slot=impl->slots[h.slot];auto expected=stamp(h,Ready);
    if(!slot.ownership.compare_exchange_strong(expected,stamp(h,Retiring),std::memory_order_acq_rel)) return false;
    // Ready never granted an audio read, so no callback acknowledgement is needed.
    slot.retiredAck.store(h.epoch,std::memory_order_release);return true;
}
bool InstanceServices::acquireLease(Generation h) noexcept {
    if(!impl->onWorker() || !validHandle(h)) return false;
    auto& slot=impl->slots[h.slot];const auto state=slot.ownership.load(std::memory_order_acquire);
    if((state>>3)!=h.epoch || (state&7)<Ready || (state&7)>Retiring || slot.leases==std::numeric_limits<unsigned>::max()) return false;
    ++slot.leases;return true;
}
bool InstanceServices::releaseLease(Generation h) noexcept {
    if(!impl->onWorker() || !validHandle(h)) return false;
    auto& slot=impl->slots[h.slot];const auto state=slot.ownership.load(std::memory_order_acquire);
    if((state>>3)!=h.epoch || !slot.leases) return false;
    --slot.leases;return true;
}
unsigned InstanceServices::reclaim() noexcept {
    if(!impl->onWorker()) return 0;
    unsigned freed=0;
    for(auto& slot:impl->slots) {
        const auto state=slot.ownership.load(std::memory_order_acquire);
        if((state&7)!=Retiring || slot.leases || slot.retiredAck.load(std::memory_order_acquire)<(state>>3)) continue;
#ifdef __APPLE__
        slot.residency.release();
#endif
        slot.asset.reset(); // The sole ordinary reclamation site, worker-only.
        impl->budget.release(slot.reservation);slot.reservation=0;
        impl->count.fetch_sub(1,std::memory_order_relaxed);
        impl->bytes.store(impl->budget.used(),std::memory_order_release);
        slot.ownership.store(state&~7ull,std::memory_order_release);++freed;
    }
    return freed;
}
const sample::SampleAsset* InstanceServices::borrowLeased(Generation h) const noexcept {
    if(!impl->onWorker() || !validHandle(h))return nullptr;
    const auto& slot=impl->slots[h.slot];const auto value=slot.ownership.load(std::memory_order_acquire);
    if((value>>3)!=h.epoch || (value&7)<Ready || (value&7)>Retiring || !slot.leases)return nullptr;
    return slot.asset.get();
}
bool InstanceServices::discardAfterQuiescence() noexcept {
    if(!impl->onWorker())return false;
    for(std::uint8_t index=0;index<2;++index){
        auto& slot=impl->slots[index];const auto state=slot.ownership.load(std::memory_order_acquire);
        const Generation generation{index,state>>3};const auto phase=state&7;
        if(phase==Building || slot.leases)return false;
        if(phase==Ready)cancelReady(generation);
        if(phase==Active)retire(generation);
        if(phase==Active || phase==Retiring)acknowledgeRetired(generation);
    }
    reclaim();return assetCount()==0;
}
std::uint64_t InstanceServices::accountedBytes() const noexcept {return impl->bytes.load(std::memory_order_acquire);}
unsigned InstanceServices::assetCount() const noexcept {return impl->count.load(std::memory_order_acquire);}
bool InstanceServices::activate(Generation h) noexcept {
    if(!validHandle(h)) return false;
    auto expected=stamp(h,Ready);
    return impl->slots[h.slot].ownership.compare_exchange_strong(expected,stamp(h,Active),std::memory_order_acq_rel);
}
bool InstanceServices::retire(Generation h) noexcept {
    if(!validHandle(h)) return false;
    auto expected=stamp(h,Active);
    return impl->slots[h.slot].ownership.compare_exchange_strong(expected,stamp(h,Retiring),std::memory_order_acq_rel);
}
const sample::SampleAsset* InstanceServices::borrow(Generation h) const noexcept {
    if(!validHandle(h)) return nullptr;
    const auto& slot=impl->slots[h.slot];const auto state=slot.ownership.load(std::memory_order_acquire);
    if(state!=stamp(h,Active) && state!=stamp(h,Retiring)) return nullptr;
    if(state==stamp(h,Retiring) && slot.retiredAck.load(std::memory_order_acquire)>=h.epoch) return nullptr;
    return slot.asset.get(); // Sole audio consumer; never retained beyond its retirement acknowledgement.
}
bool InstanceServices::acknowledgeRetired(Generation h) noexcept {
    if(!validHandle(h)) return false;
    auto& slot=impl->slots[h.slot];
    if(slot.ownership.load(std::memory_order_acquire)!=stamp(h,Retiring) ||
       slot.retiredAck.load(std::memory_order_relaxed)>=h.epoch) return false;
    slot.retiredAck.store(h.epoch,std::memory_order_release);return true;
}
}
