// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "sample/SampleAsset.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <sys/mman.h>
#include <unistd.h>

namespace marbls::plugin {
struct MacPages {
    static std::size_t size() noexcept {return getpagesize();}
    static bool lock(const void* address,std::size_t bytes) noexcept {return mlock(address,bytes)==0;}
    static void unlock(const void* address,std::size_t bytes) noexcept {munlock(address,bytes);}
};

// Worker-owned, just like the PCM allocation. Only complete pages inside
// the plane are eligible, so releasing them cannot unwire a neighbour.
template<class Pages=MacPages>
class PcmResidency {
public:
    PcmResidency()=default;
    PcmResidency(const PcmResidency&)=delete;
    PcmResidency& operator=(const PcmResidency&)=delete;
    ~PcmResidency(){release();}

    bool acquire(const sample::Pcm& pcm) noexcept {
        if(held)return false;
        const auto page=Pages::size();
        if(!page)return false;
        std::size_t total=0;
        std::visit([&](const auto& planes){
            for(unsigned i=0;i<planes.size();++i){
                const auto& plane=planes[i];
                const auto base=reinterpret_cast<std::uintptr_t>(plane.data());
                const auto start=(base+page-1)/page*page;
                const auto end=(base+plane.size()*sizeof(plane[0]))/page*page;
                ranges[i]={reinterpret_cast<const void*>(start),end>start?end-start:0};
                total+=ranges[i].bytes;
            }
        },pcm);
        if(!total || total>perAsset)return false;
        auto used=reserved.load(std::memory_order_relaxed);
        do {
            if(used>limit-total)return false;
        }while(!reserved.compare_exchange_weak(used,used+total,std::memory_order_relaxed));
        held=total;
        for(const auto& range:ranges){
            if(range.bytes && !Pages::lock(range.address,range.bytes)){
                release();return false;
            }
            ++acquired;
        }
        return true;
    }

    void release() noexcept {
        while(acquired){
            const auto& range=ranges[--acquired];
            if(range.bytes)Pages::unlock(range.address,range.bytes);
        }
        if(held){reserved.fetch_sub(held,std::memory_order_relaxed);held=0;}
    }
private:
    // Shared across both generations and all instances in this module.
    static constexpr std::size_t perAsset=16*1024*1024,limit=64*1024*1024;
    inline static std::atomic<std::size_t> reserved{};
    struct Range {const void* address;std::size_t bytes;};
    std::array<Range,2> ranges{};
    std::size_t held{};
    unsigned acquired{};
};
}
