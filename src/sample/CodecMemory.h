// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstddef>
#include <cstdint>
namespace marbls::sample {
struct CodecMemoryLedger;
// Fixed source/hash/probe/packet buffers and bounded JUCE PCM reader structures.
// This allowance is separate from dynamically tracked FLAC/Vorbis allocations.
inline constexpr std::uint64_t fixedDecodeScratch=2ull*1024*1024;
inline constexpr std::uint64_t maximumCodecHeap=128ull*1024*1024-fixedDecodeScratch;
// Worker-local codec allocation scope. Nested decode scopes share its ceiling.
class CodecMemoryScope {
public:
    explicit CodecMemoryScope(std::uint64_t ceiling=maximumCodecHeap,std::uint64_t failAllocation=0) noexcept;
    ~CodecMemoryScope();
    CodecMemoryScope(const CodecMemoryScope&)=delete;
    CodecMemoryScope& operator=(const CodecMemoryScope&)=delete;
    std::uint64_t peakBytes() const noexcept;
    std::uint64_t liveBytes() const noexcept;
    std::uint64_t allocationCount() const noexcept;
    bool failed() const noexcept;
    void releaseFailedAllocations() noexcept;
private:
    alignas(std::max_align_t) std::byte storage[128]{};
    CodecMemoryLedger* ledger{};CodecMemoryLedger* previous{};bool owns=false;
};
bool codecAllocationFailed() noexcept;
}
