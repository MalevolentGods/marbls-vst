// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "plugin/RuntimeDiagnostics.h"
#include <array>
#include <cstdint>
namespace marbls::test {
enum class Forbidden : unsigned { Allocate, Free, Lock, Wait, File, Network, UI, Count };
struct GuardCounts {
    std::array<std::uint64_t, static_cast<unsigned>(Forbidden::Count)> violations{};
    std::uint64_t entries{}, exits{}, unavailable{};
    std::uint64_t count(Forbidden c) const noexcept { return violations[static_cast<unsigned>(c)]; }
    bool clean() const noexcept;
};
void resetGuards() noexcept; // Quiescent tests only.
GuardCounts guardCounts() noexcept;
void forbidden(Forbidden) noexcept; // Explicit hook for audited non-interposed APIs.
class RealtimeScope {
public:
    explicit RealtimeScope(bool enabled = true) noexcept;
    ~RealtimeScope();
    RealtimeScope(const RealtimeScope&) = delete;
    RealtimeScope& operator=(const RealtimeScope&) = delete;
private:
    int slot_{-1};
};
struct BoundaryProbe {
    plugin::RuntimeDiagnostics* timing{};
    std::uint64_t (*clock)() noexcept = plugin::monotonicTicks;
    bool guards{true};
};
// Surround only the SDK entry, after host buffers are prepared. Destruction
// timestamps the returned call before publishing bounded timing bookkeeping.
class SdkEntryScope {
public:
    SdkEntryScope(BoundaryProbe*, plugin::EntryKind, std::uint32_t frames, std::uint32_t rate) noexcept;
    ~SdkEntryScope();
private:
    BoundaryProbe* probe_;
    RealtimeScope guard_;
    plugin::TimingToken token_{};
};
}
