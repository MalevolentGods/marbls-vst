// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "plugin/InstanceServices.h"
#include <atomic>
namespace marbls::test {
inline constexpr std::uint64_t MiB=1024*1024;
inline std::unique_ptr<const sample::SampleAsset> smallAsset(void* counter=nullptr) {
    if(counter) static_cast<std::atomic<int>*>(counter)->fetch_add(1);
    state::SampleIdentity identity;identity.frames=1;identity.rate=48000;identity.audio[0]=42;
    sample::IntegerPlanes planes;planes[0]={123456789};
    return std::make_unique<const sample::SampleAsset>(identity,state::SourceProvenance{},std::move(planes));
}
inline std::unique_ptr<const sample::SampleAsset> failedAllocation(void*) { throw std::bad_alloc(); }
}
