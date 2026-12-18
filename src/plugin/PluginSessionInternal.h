// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PluginSession.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
namespace marbls::plugin {
struct PluginSession::Impl {
    const state::PatchState initial;
    InstanceServices assets{108ull*1024*1024}; // 96 MiB services + 12 MiB preallocated runtime/table allowance.
    state::StateCoordinator coordinator;
    sample::ImportService importer;
    state::SafetyLatches safety;
    state::SnapshotSlots<EditorTelemetry> displaySlots;
    mutable std::mutex displayMutex;
    mutable EditorTelemetry displayCache;
    RuntimeDiagnostics diagnostics{systemTimebase()};
    TimingAssessment timingAssessment{diagnostics.timebase()};
    mutable std::mutex timingMutex;
    std::atomic<bool> closing{false};
    std::atomic<std::uint64_t> editorStateChanges{0};
    state::Accepted trackStateChange(state::Accepted accepted) noexcept {
        if(accepted.status==state::AcceptStatus::Accepted)editorStateChanges.fetch_add(1,std::memory_order_release);
        return accepted;
    }
    std::mutex admission,wakeMutex,shutdownMutex;
    std::condition_variable wake;
    std::thread worker,monitor;
    explicit Impl(sample::ImportOptions);
    ~Impl();
    void run() noexcept;
    void monitorTiming() noexcept;
    void drainTiming() noexcept;
    void shutdown() noexcept; // Processor lifecycle, only after audio is quiescent.
};
}
