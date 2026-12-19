// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "SnapshotBroker.h"
#include "PresetBank.h"
#include "StateCodec.h"
#include <memory>
namespace marbls::control {class RuntimeEngineState; class ClockBridge;}
namespace marbls::state {
enum class AcceptStatus { Accepted, Busy, Invalid };
struct Accepted {AcceptStatus status=AcceptStatus::Invalid;std::uint64_t revision=0;};
struct AudioCommand {
    Command command;
    const PatchState* target=nullptr;
    SnapshotHandle targetHandle;
    bool foldedOnRestore=false;
    const control::RuntimeEngineState* workingEngine=nullptr;
    const control::RuntimeEngineState* restartEngine=nullptr;
    bool safetyTarget=false;
    bool replayPrefix=false;
    void* owner=nullptr; // Internal lifetime token; never serialized.
    std::uint64_t ownerEpoch=0;
};
struct AudioRestoration {
    const PatchState* patch=nullptr;
    const control::RuntimeEngineState* workingEngine=nullptr;
    const control::RuntimeEngineState* restartEngine=nullptr;
    sample::Generation generation;
};
// Coordinator methods serialize off audio. Audio methods consume immutable
// commands/targets and publish owned complete snapshots; they never touch mirror.
class StateCoordinator {
public:
    explicit StateCoordinator(const PatchState&,std::uint64_t saveCapacity=maxPayloadBytes);
    ~StateCoordinator();
    StateCoordinator(const StateCoordinator&)=delete;
    StateCoordinator& operator=(const StateCoordinator&)=delete;
    Accepted edit(plugin::ParamId,double);
    Accepted setRegion(Region);
    Accepted setSliceCount(std::uint32_t);
    Accepted moveBoundary(unsigned,std::uint64_t);
    Accepted install(const PatchState&,IntentKind=IntentKind::Install);
    Accepted applyPreset(const PresetSettings&);
    Accepted replaceSample(sample::Generation,const SampleIdentity&,const SourceProvenance&,const MediaReference&,const PresetSettings* = nullptr);
    Accepted relinkSample(sample::Generation,const SampleIdentity& expected,const MediaReference&,const MediaReference* expectedReference=nullptr);
    Accepted updateReference(const SampleIdentity&,const MediaReference& expected,const MediaReference& replacement);
    Accepted captureIntent();
    Accepted captureStopped();
    Accepted resetToCapture();
    Accepted newPattern();
    Accepted auditionIntent(unsigned);
    bool refresh();
    bool refreshPending();
    bool saveValues(PatchState&);
    EncodedState save(std::span<std::uint8_t>);
    std::uint64_t pendingCount();
    bool takeAudioCommand(AudioCommand&) noexcept;
    bool takeSafetyReset(AudioCommand&) noexcept;
    bool releaseAudioCommand(const AudioCommand&) noexcept;
    // A prepared bridge supplies live engine values in place of the patch archives.
    bool publishCompleted(const PatchState&,control::ClockBridge* = nullptr) noexcept;
    // Worker prepares one independent state generation. The previous desired
    // patch remains authoritative until commit; failure/cancel never changes it.
    std::optional<SnapshotHandle> stageRestoration(const PatchState&);
    bool commitRestoration(SnapshotHandle,sample::Generation);
    bool cancelRestoration(SnapshotHandle);
    void reclaimRestorations(void*,void(*discardReady)(void*,sample::Generation));
    bool hasPlayableSource() const noexcept;
    bool restorationPending() const noexcept;
    bool takeRestoration(AudioRestoration&) noexcept;
private:
    struct Impl;
    struct Ownership;
    std::unique_ptr<Ownership> owner;
};
}
