// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "sample/SampleAsset.h"
#include <array>
#include <atomic>
#include <optional>
#include <type_traits>
#include <limits>
namespace marbls::state {
struct SnapshotHandle {
    std::uint32_t slot=0;
    std::uint64_t epoch=0;
    bool operator==(const SnapshotHandle&) const = default;
};
template<class T,std::size_t Capacity=3> class SnapshotSlots {
    static_assert(std::is_trivially_copyable_v<T>);
    static_assert(Capacity>0 && std::atomic<std::uint64_t>::is_always_lock_free);
    struct Slot {std::atomic<std::uint64_t> ownership{0};T value{};};
    std::array<Slot,Capacity> slots;
    std::uint64_t nextEpoch=1;
public:
    struct Read {SnapshotHandle handle;const T* value=nullptr;};
    // Free=0, Writing=1, Published=2, Reading=3, with the epoch in the high bits.
    // Each slot is attempted once. A stalled reader never induces a retry loop.
    std::optional<SnapshotHandle> publish(const T& value) noexcept {
        return publishWith([&](T& slot) noexcept {slot=value;});
    }
    // Fill large snapshots directly under Writing ownership, before release.
    template<class Fill>
    std::optional<SnapshotHandle> publishWith(Fill fill) noexcept {
        static_assert(std::is_nothrow_invocable_v<Fill,T&>);
        if(nextEpoch>(std::numeric_limits<std::uint64_t>::max()>>2))return {};
        for(std::uint32_t i=0;i<Capacity;++i) {
            auto expected=slots[i].ownership.load(std::memory_order_acquire);
            if((expected&3)!=0)continue;
            const auto epoch=nextEpoch;
            if(!slots[i].ownership.compare_exchange_strong(expected,(epoch<<2)|1,std::memory_order_acq_rel))continue;
            ++nextEpoch;fill(slots[i].value);
            slots[i].ownership.store((epoch<<2)|2,std::memory_order_release);
            return SnapshotHandle{i,epoch};
        }
        return {};
    }
    std::optional<Read> acquire(SnapshotHandle handle) noexcept {
        if(handle.slot>=Capacity || !handle.epoch || handle.epoch>(std::numeric_limits<std::uint64_t>::max()>>2))return {};
        auto expected=(handle.epoch<<2)|2;
        if(!slots[handle.slot].ownership.compare_exchange_strong(expected,(handle.epoch<<2)|3,std::memory_order_acq_rel))return {};
        return Read{handle,&slots[handle.slot].value};
    }
    std::optional<Read> acquireLatest() noexcept {
        SnapshotHandle latest;
        for(std::uint32_t i=0;i<Capacity;++i) {
            const auto value=slots[i].ownership.load(std::memory_order_acquire);
            if((value&3)==2 && (value>>2)>latest.epoch)latest={i,value>>2};
        }
        return latest.epoch ? acquire(latest) : std::optional<Read>{};
    }
    bool release(SnapshotHandle handle) noexcept {
        if(handle.slot>=Capacity || !handle.epoch || handle.epoch>(std::numeric_limits<std::uint64_t>::max()>>2))return false;
        auto expected=(handle.epoch<<2)|3;
        return slots[handle.slot].ownership.compare_exchange_strong(expected,handle.epoch<<2,std::memory_order_acq_rel);
    }
    bool discard(SnapshotHandle handle) noexcept {
        if(handle.slot>=Capacity || !handle.epoch || handle.epoch>(std::numeric_limits<std::uint64_t>::max()>>2))return false;
        auto expected=(handle.epoch<<2)|2;
        return slots[handle.slot].ownership.compare_exchange_strong(expected,handle.epoch<<2,std::memory_order_acq_rel);
    }
};
inline constexpr std::size_t bridgeCapacity=32, commandCapacity=32, eventCapacity=960;
inline constexpr std::uint64_t maxSaveBytes=1024*1024;
template<class T, std::size_t Capacity> class Mailbox {
    static_assert(std::is_trivially_copyable_v<T>);
    std::array<T,Capacity> values{};
    std::atomic<std::uint64_t> written{0}, read{0};
public:
    bool tryPush(const T& value) noexcept {
        const auto tail=written.load(std::memory_order_relaxed);
        if(tail==std::numeric_limits<std::uint64_t>::max() ||
           tail-read.load(std::memory_order_acquire)>=Capacity) return false;
        values[tail%Capacity]=value;
        written.store(tail+1,std::memory_order_release);return true;
    }
    bool tryPop(T& destination) noexcept {
        const auto head=read.load(std::memory_order_relaxed);
        if(head==written.load(std::memory_order_acquire)) return false;
        destination=values[head%Capacity];
        read.store(head+1,std::memory_order_release);return true;
    }
};
enum class CommandKind : std::uint8_t { SetParameter, SetRegion, SetSlices, Capture, Reset, NewPattern, Audition, ReplaceAsset, InstallPatch, CaptureComplete, Cancelled, RelinkAsset };
struct Command {
    std::uint64_t revision=0;
    CommandKind kind=CommandKind::SetParameter;
    plugin::ParamId parameter=0;
    double value=0;
    sample::Generation target;
    SnapshotHandle stateTarget;
    std::uint64_t argument=0;
    std::uint32_t seed=0;
    bool foldedOnRestore=false;
};
// One shared 32-entry pool serves pending commands AND accepted-intent journal.
// Coordinator methods are serialized; consume is the sole audio consumer.
class IntentJournal {
    struct Entry { Command command; std::uint64_t bytes=0; };
    std::array<Entry,commandCapacity> entries{};
    std::atomic<std::uint64_t> accepted{0}, consumed{0};
    std::uint64_t retired=0, retiredRevision=0, nextRevision=0, baseBytes=0, reservedBytes=0;
    std::optional<Command> staged;
public:
    explicit IntentJournal(std::uint64_t base,std::uint64_t initialRevision=0)
        : retiredRevision(initialRevision),nextRevision(initialRevision),baseBytes(base) {}
    std::optional<std::uint64_t> accept(Command, std::uint64_t serializedBytes) noexcept;
    std::optional<std::uint64_t> reserveSafetyRevision() noexcept;
    void cancelReservationsThrough(std::uint64_t) noexcept;
    bool consume(Command&) noexcept;
    bool acknowledge(std::uint64_t revision) noexcept;
    bool consumedThrough(std::uint64_t revision) const noexcept;
    bool acknowledgeAndRebase(std::uint64_t revision,std::uint64_t base) noexcept;
    bool rebase(std::uint64_t base) noexcept;
    std::optional<Command> pendingAt(std::size_t offset) const noexcept;
    bool stageContinuous(plugin::ParamId, double) noexcept;
    std::optional<std::uint64_t> acceptStaged(std::uint64_t serializedBytes) noexcept;
    std::uint64_t count() const noexcept;
    std::uint64_t saveBytes() const noexcept;
};
enum Safety : std::uint32_t { Stop=1, Bypass=2, Panic=4 };
class SafetyLatches {
    std::atomic<std::uint32_t> flags{0};
    std::atomic<std::uint64_t> resetTarget{0};
public:
    void request(std::uint32_t) noexcept;
    std::uint32_t take() noexcept;
    bool requestReset(sample::Generation) noexcept;
    std::optional<sample::Generation> takeReset() noexcept;
};
}
