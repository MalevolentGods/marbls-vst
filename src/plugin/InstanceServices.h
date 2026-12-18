// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "sample/SampleAsset.h"
#include <memory>
#include <optional>
namespace marbls::plugin {
// Serialized worker/coordinator accounting. Tests can exercise byte boundaries
// with logical reservations without allocating gigabytes of fixture memory.
class MemoryBudget {
    std::uint64_t usedBytes=0;
public:
    static constexpr std::uint64_t steadyLimit=768ull*1024*1024, replacementLimit=1536ull*1024*1024;
    bool reserve(std::uint64_t bytes, bool replacement) noexcept {
        const auto ceiling=replacement ? replacementLimit : steadyLimit;
        if(usedBytes>ceiling || bytes>ceiling-usedBytes) return false;
        usedBytes+=bytes;return true;
    }
    bool release(std::uint64_t bytes) noexcept {
        if(bytes>usedBytes) return false;
        usedBytes-=bytes;return true;
    }
    std::uint64_t used() const noexcept { return usedBytes; }
};
class InstanceServices {
public:
    static constexpr std::uint64_t steadyLimit=768ull*1024*1024, replacementLimit=1536ull*1024*1024;
    using Generation=sample::Generation;
    using Builder=std::unique_ptr<const sample::SampleAsset>(*)(void*);
    explicit InstanceServices(std::uint64_t fixedAccountedBytes);
    ~InstanceServices(); // Non-processing lifecycle only, after explicit worker cleanup.
    InstanceServices(const InstanceServices&)=delete;
    InstanceServices& operator=(const InstanceServices&)=delete;
    bool bindWorker() noexcept;
    std::optional<Generation> prepare(std::uint64_t decodedBytes, std::uint64_t totalBytes, Builder, void*) noexcept;
    bool cancelReady(Generation) noexcept;
    bool acquireLease(Generation) noexcept;
    bool releaseLease(Generation) noexcept;
    const sample::SampleAsset* borrowLeased(Generation) const noexcept; // Worker only; requires an outstanding lease.
    unsigned reclaim() noexcept;
    // Worker only; caller has already established host/audio quiescence.
    bool discardAfterQuiescence() noexcept;
    std::uint64_t accountedBytes() const noexcept;
    unsigned assetCount() const noexcept;
    // Audio methods: no allocation/free/lock/retry. Active/retiring assets remain
    // immutable until the audio acknowledgement AND every worker lease are gone.
    bool activate(Generation) noexcept;
    bool retire(Generation) noexcept;
    const sample::SampleAsset* borrow(Generation) const noexcept;
    bool acknowledgeRetired(Generation) noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
