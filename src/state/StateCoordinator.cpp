// SPDX-License-Identifier: AGPL-3.0-only
#include "StateCoordinator.h"
#include "control/ClockBridge.h"
#include "control/BeatScheduler.h"
#include "PatternActions.h"
#include <algorithm>
#include <limits>
#include <mutex>
namespace marbls::state {
namespace {
constexpr std::uint64_t ordinaryReservation=64, captureReservation=65536;
// Field archives include parameter IDs in addition to the in-memory doubles.
constexpr std::uint64_t replayReservation=sizeof(CaptureReplay)+4096;
CommandKind commandKind(IntentKind kind) {
    switch(kind) {
        case IntentKind::Parameter:return CommandKind::SetParameter;
        case IntentKind::Install:return CommandKind::InstallPatch;
        case IntentKind::Reset:return CommandKind::Reset;
        case IntentKind::NewPattern:return CommandKind::NewPattern;
        case IntentKind::Capture:return CommandKind::Capture;
        case IntentKind::Audition:return CommandKind::Audition;
        case IntentKind::Region:return CommandKind::SetRegion;
        case IntentKind::Slices:return CommandKind::SetSlices;
        case IntentKind::CaptureComplete:return CommandKind::CaptureComplete;
        case IntentKind::Cancelled:return CommandKind::Cancelled;
    }
    return CommandKind::SetParameter;
}
IntentKind intentKind(CommandKind kind) {
    switch(kind) {
        case CommandKind::InstallPatch:case CommandKind::ReplaceAsset:case CommandKind::RelinkAsset:return IntentKind::Install;
        case CommandKind::SetRegion:return IntentKind::Region;
        case CommandKind::SetSlices:return IntentKind::Slices;
        case CommandKind::CaptureComplete:return IntentKind::CaptureComplete;
        case CommandKind::Cancelled:return IntentKind::Cancelled;
        case CommandKind::Reset:return IntentKind::Reset;
        case CommandKind::NewPattern:return IntentKind::NewPattern;
        case CommandKind::Capture:return IntentKind::Capture;
        case CommandKind::Audition:return IntentKind::Audition;
        default:return IntentKind::Parameter;
    }
}
bool fullTarget(CommandKind kind) {
    return kind==CommandKind::InstallPatch || kind==CommandKind::ReplaceAsset || kind==CommandKind::Reset || kind==CommandKind::NewPattern ||
        kind==CommandKind::SetRegion || kind==CommandKind::SetSlices || kind==CommandKind::CaptureComplete || kind==CommandKind::RelinkAsset;
}
bool stageEngine(const GeneratorArchive& archive,control::RuntimeEngineState& target){
    if(archive.version!=1 || !archive.size || archive.size>archive.bytes.size())return false;
    control::EngineSnapshot snapshot;snapshot.size=archive.size;std::copy_n(archive.bytes.begin(),archive.size,snapshot.bytes.begin());
    control::MarblesEngine staging;if(!staging.restore(snapshot))return false;staging.captureRuntime(target);return target.ready();
}
void capturePatch(PatchState& patch,std::uint64_t revision){
    auto& capture=patch.captured;capture.present=true;capture.sample=patch.sample;capture.region=patch.region;capture.slices=patch.slices;
    capture.beatRestart=patch.working.beat.random;capture.controls=patch.controls;capture.restart=patch.working.engine;capture.seedSequence=patch.working.seedSequence;
    capture.actionOrdinal=patch.working.actionOrdinal;capture.latestSeed=patch.working.latestSeed;capture.factoryScales=patch.factoryScales;capture.revision=revision;
}
void resetBridge(PatchState& target){
    const auto rate=target.working.bridge.hostRate;const auto latency=target.working.bridge.latency;
    target.working.bridge={};target.working.bridge.hostRate=rate;target.working.bridge.latency=latency;
    for(std::size_t i=0;i<plugin::parameterCount;++i)target.working.bridge.automationEndpoints[i]=*plugin::toNormalized(plugin::parameters()[i].id,target.controls.values[i]);
}
void replayPrefix(CaptureReplay& replay,const PatchState& patch,std::uint64_t revision){
    replay={};replay.revision=revision;replay.sample=patch.sample;replay.region=patch.region;replay.slices=patch.slices;
    replay.controls=patch.controls;replay.working=patch.working;
}
// Reuse a read-only empty value instead of materializing several large replay
// aggregates on the default macOS worker stack during restoration staging.
void clearReplay(CaptureReplay& value){static const CaptureReplay empty;value=empty;}
void seedWorking(PatchState& patch,const ReplayTarget& target){
    control::MarblesEngine engine;engine.init(target.latestSeed);control::EngineSnapshot snapshot;engine.save(snapshot);
    patch.working.engine={};patch.working.engine.size=snapshot.size;std::copy_n(snapshot.bytes.begin(),snapshot.size,patch.working.engine.bytes.begin());
    patch.working.seedSequence=target.seedSequence;patch.working.actionOrdinal=target.actionOrdinal;patch.working.latestSeed=target.latestSeed;
    // This target follows a pending Capture, which establishes the restart
    // baseline before the seed is applied. Retain the original initial archive.
    patch.working.beat={};patch.working.beat.random=control::BeatScheduler::seeds(target.latestSeed);
    resetBridge(patch);
}
}
struct StateCoordinator::Impl {
    std::mutex coordinator;
    std::optional<SnapshotHandle> publishedCompleted; // Sole audio publisher owns this handle.
    struct PreparedTarget {PatchState patch;control::RuntimeEngineState working,restart;bool engine=false;};
    SnapshotSlots<PreparedTarget> snapshots;
    SnapshotSlots<PreparedTarget,2> targets;
    SnapshotSlots<PreparedTarget,2> resets;
    SnapshotSlots<PreparedTarget,1> replayStarts;
    CaptureReplay replay;
    std::atomic<std::uint64_t> latestReset{0};
    std::optional<SnapshotHandle> publishedReset;
    PreparedTarget staging; // Serialized off-audio scratch; never a worker stack copy.
    PreparedTarget restored;
    sample::Generation restoredGeneration;
    std::atomic<unsigned> readers{0};
    std::uint64_t identity=0; // Assigned once, before this core is published.
    PatchState refreshScratch;
    CaptureReplay replayScratch;
    std::unique_ptr<IntentJournal> journal;
    PatchState mirror;
    std::array<std::uint8_t,maxPayloadBytes+stateHeaderBytes> scratch{};
    std::uint64_t capacity,padding=0,basePayload=0,accepted=0,completed=0,barrier=0,lastSnapshot=0,resetRevision=0,cancelledCaptureThrough=0;
    bool valid=false;
    Impl(const PatchState& initial,std::uint64_t limit) : mirror(initial),capacity(limit) {
        if(limit>maxPayloadBytes)return;
        const auto encoded=encodeState(initial,scratch);
        if(encoded.error!=StateError::None)return;
        staging.patch=initial;clearReplay(staging.patch.replay);staging.patch.pendingIntentCount=0;staging.patch.pendingIntents={};staging.patch.pendingResetRevision=0;
        staging.patch.acceptedRevision=staging.patch.completedRevision=staging.patch.working.completedRevision=initial.acceptedRevision;
        const auto base=encodeState(staging.patch,scratch);if(base.error!=StateError::None)return;
        basePayload=base.size-stateHeaderBytes;
        if(basePayload>limit)return;
        padding=maxPayloadBytes-limit;
        completed=initial.completedRevision;accepted=initial.acceptedRevision;resetRevision=initial.pendingResetRevision;barrier=std::max(completed,resetRevision);replay=initial.replay;
        journal=std::make_unique<IntentJournal>(padding+basePayload+(replay.revision?replayReservation:0),std::max({completed,initial.supersededRevision,initial.pendingResetRevision}));
        if(initial.pendingResetRevision){
            staging.patch=initial;staging.patch.pendingIntentCount=0;staging.patch.pendingIntents={};
            staging.patch.pendingResetRevision=0;clearReplay(staging.patch.replay);
            staging.patch.acceptedRevision=staging.patch.completedRevision=staging.patch.working.completedRevision=initial.pendingResetRevision;
            // Later folded edits are already in this saved mirror. Reapplying
            // the old captured controls here would erase those accepted edits.
            if(!stageEngine(staging.patch.working.engine,staging.working) || !stageEngine(staging.patch.captured.present?staging.patch.captured.restart:staging.patch.working.initialRestart,staging.restart))return;
            staging.engine=true;publishedReset=resets.publish(staging);if(!publishedReset)return;
            latestReset.store((publishedReset->epoch<<1)|publishedReset->slot,std::memory_order_release);
        }
        // Build replay targets off audio. Prefix state is separate from the two
        // ordinary targets so a Capture cannot consume their delivery slots.
        staging.patch=initial;clearReplay(staging.patch.replay);staging.patch.pendingIntentCount=0;staging.patch.pendingIntents={};staging.patch.pendingResetRevision=0;
        if(replay.revision){staging.patch.sample=replay.sample;staging.patch.region=replay.region;staging.patch.slices=replay.slices;staging.patch.controls=replay.controls;staging.patch.working=replay.working;}
        unsigned replayTarget=0;
        for(unsigned i=0;i<initial.pendingIntentCount;++i) {
            const auto& intent=initial.pendingIntents[i];Command command;
            command.kind=commandKind(intent.kind);command.parameter=intent.parameter;command.value=intent.value;
            command.seed=intent.seed;command.foldedOnRestore=intent.folded;
            if(replay.revision && intent.revision==replay.revision){
                if(!stageEngine(staging.patch.working.engine,staging.working) || !stageEngine(staging.patch.captured.present?staging.patch.captured.restart:staging.patch.working.initialRestart,staging.restart))return;
                staging.engine=true;const auto h=replayStarts.publish(staging);if(!h)return;command.stateTarget=*h;
            }else if(!intent.folded && fullTarget(command.kind)){
                if(replayTarget>=replay.targetCount)return;const auto& t=replay.targets[replayTarget++];if(t.revision!=intent.revision)return;
                staging.patch.region=t.region;staging.patch.slices=t.slices;staging.patch.controls=t.controls;staging.engine=false;
                if(command.kind==CommandKind::NewPattern)seedWorking(staging.patch,t);
                if(command.kind==CommandKind::CaptureComplete)staging.patch.captured=t.captured;
                if(command.kind==CommandKind::NewPattern || command.kind==CommandKind::CaptureComplete){
                    if(!stageEngine(staging.patch.working.engine,staging.working) || !stageEngine(staging.patch.captured.present?staging.patch.captured.restart:staging.patch.working.initialRestart,staging.restart))return;
                    staging.engine=true;
                }
                const auto h=targets.publish(staging);if(!h)return;command.stateTarget=*h;
            }else if(!intent.folded && command.kind==CommandKind::SetParameter)plugin::setParameter(staging.patch.controls,command.parameter,command.value);
            const auto reservation=intent.kind==IntentKind::Capture?captureReservation:ordinaryReservation;
            const auto revision=journal->accept(command,reservation);
            if(!revision || *revision!=intent.revision)return;
            if(fullTarget(command.kind))barrier=*revision;
        }
        restored.patch=initial;restored.patch.pendingIntentCount=0;restored.patch.pendingIntents={};clearReplay(restored.patch.replay);
        if(!stageEngine(initial.working.engine,restored.working) ||
           !stageEngine(initial.captured.present?initial.captured.restart:initial.working.initialRestart,restored.restart))return;
        restored.engine=true;
        mirror.pendingIntentCount=0;mirror.pendingIntents={};clearReplay(mirror.replay);valid=true;
    }
    void targetFromMirror(PatchState& target) const {
        // The internal mirror folds accepted edits but deliberately omits the
        // journal. A target is a complete value, so validate its temporary
        // revision baseline as coherent; installLocked restores the real
        // completed revision in the exported mirror and reserves the journal.
        target=mirror;
        target.acceptedRevision=target.completedRevision=target.working.completedRevision=accepted;
        target.pendingResetRevision=0;
        target.pendingIntentCount=0;target.pendingIntents={};
    }
    PatchState targetFromMirror() const {
        PatchState target;targetFromMirror(target);return target;
    }
    // Import runs on a small worker stack. After refreshLocked, its scratch
    // is free until the next refresh under this same coordinator lock.
    PatchState& mediaTarget() {
        targetFromMirror(refreshScratch);
        return refreshScratch;
    }
    Accepted installLocked(const PatchState& source,IntentKind kind,sample::Generation generation={},std::optional<CommandKind> action={}) {
    if(!valid || (kind!=IntentKind::Install && kind!=IntentKind::Reset && kind!=IntentKind::NewPattern) || source.pendingIntentCount)return {};
    const auto encoded=encodeState(source,scratch);
    if(encoded.error!=StateError::None)return {};
    if(accepted==std::numeric_limits<std::uint64_t>::max() || journal->count()==commandCapacity)return {AcceptStatus::Busy,0};
    const auto operation=action.value_or(generation?CommandKind::ReplaceAsset:commandKind(kind));
    const bool referenceOnly=operation==CommandKind::RelinkAsset;
    const bool cancelsReplay=operation==CommandKind::ReplaceAsset || operation==CommandKind::InstallPatch || operation==CommandKind::Reset;
    if(replay.revision && !cancelsReplay && !referenceOnly && replay.targetCount==replay.targets.size())return {AcceptStatus::Busy,0};
    auto& target=staging;auto& prepared=target.patch;prepared=source;target.engine=false;const auto next=accepted+1;
    prepared.acceptedRevision=prepared.completedRevision=prepared.working.completedRevision=next;
    prepared.supersededRevision=mirror.supersededRevision;
    if(prepared.captured.present)prepared.captured.revision=std::min(prepared.captured.revision,next);
    const auto newBase=encoded.size-stateHeaderBytes;
    const auto replayBytes=replay.revision?replayReservation:0;
    if(!journal->rebase(padding+newBase+replayBytes))return {AcceptStatus::Busy,0};
    if(!referenceOnly && (generation || kind==IntentKind::Reset || kind==IntentKind::NewPattern || action==CommandKind::CaptureComplete)){
        if(!stageEngine(prepared.working.engine,target.working) ||
           !stageEngine(prepared.captured.present?prepared.captured.restart:prepared.working.initialRestart,target.restart)){
            journal->rebase(padding+basePayload+replayBytes);return {};
        }
        target.engine=true;
    }
    const auto handle=targets.publish(target);
    if(!handle) {journal->rebase(padding+basePayload+replayBytes);return {AcceptStatus::Busy,0};}
    Command command;command.kind=operation;command.target=generation;command.stateTarget=*handle;command.seed=prepared.working.latestSeed;
    const auto revision=journal->accept(command,ordinaryReservation);
    if(!revision) {
        targets.discard(*handle);journal->rebase(padding+basePayload+replayBytes);
        return {AcceptStatus::Busy,0};
    }
    basePayload=newBase;accepted=*revision;barrier=*revision;
    if(cancelsReplay){cancelledCaptureThrough=*revision;replay={};journal->rebase(padding+basePayload);}
    else if(replay.revision && !referenceOnly){
        auto& t=replay.targets[replay.targetCount++];t.revision=*revision;t.seedSequence=prepared.working.seedSequence;t.actionOrdinal=prepared.working.actionOrdinal;t.latestSeed=prepared.working.latestSeed;
        t.controls=prepared.controls;t.region=prepared.region;t.slices=prepared.slices;
        if(operation==CommandKind::CaptureComplete)t.captured=prepared.captured;
    }
    prepared.completedRevision=prepared.working.completedRevision=completed;
    mirror=prepared;return {AcceptStatus::Accepted,*revision};
    }
    bool exportValues(PatchState& destination) const {
        if(!valid)return false;
        destination=mirror;destination.acceptedRevision=accepted;destination.completedRevision=completed;
        destination.pendingResetRevision=resetRevision>completed?resetRevision:0;destination.replay=replay;
        destination.pendingIntentCount=0;destination.pendingIntents={};
        for(unsigned i=0;i<journal->count();++i) {
            const auto command=journal->pendingAt(i);if(!command)return false;
            if(command->revision<=destination.supersededRevision)continue;
            const auto kind=command->kind==CommandKind::Capture && command->revision<=cancelledCaptureThrough?IntentKind::Cancelled:intentKind(command->kind);
            const bool folded=command->foldedOnRestore || (kind!=IntentKind::Capture && kind!=IntentKind::Audition && (kind==IntentKind::Cancelled || command->kind==CommandKind::RelinkAsset || !replay.revision || command->revision<replay.revision));
            destination.pendingIntents[destination.pendingIntentCount++]={command->revision,kind,command->parameter,command->value,command->seed,folded};
        }
        return true;
    }
    // Only the serialized coordinator reconstructs the field archives. The
    // producer can keep publishing to other slots while this read is held.
    bool unpackCompleted(const PreparedTarget& source) {
        refreshScratch=source.patch;
        if(!source.engine)return true;
        control::MarblesEngine stagingEngine;
        auto archive=[&](const control::RuntimeEngineState& value,GeneratorArchive& destination){
            if(!stagingEngine.applyRuntime(value))return false;
            control::EngineSnapshot snapshot;
            stagingEngine.save(snapshot);
            if(!snapshot.size)return false;
            destination={};
            destination.size=snapshot.size;
            std::copy_n(snapshot.bytes.begin(),snapshot.size,destination.bytes.begin());
            return true;
        };
        return archive(source.working,refreshScratch.working.engine) &&
               (!refreshScratch.captured.present || archive(source.restart,refreshScratch.captured.restart));
    }
    bool refreshLocked() {
        if(!valid)return false;
        for(unsigned attempt=0;attempt<3;++attempt) {
            auto read=snapshots.acquireLatest();if(!read)return false;
            const auto epoch=read->handle.epoch;
            if(epoch<=lastSnapshot) {snapshots.release(read->handle);continue;}
            lastSnapshot=epoch;
            // Reading ownership makes this bounded copy race-free; audio cannot
            // reuse the source slot until it is explicitly released.
            const bool unpacked=unpackCompleted(*read->value);
            snapshots.release(read->handle);
            if(!unpacked)return false;
            auto& candidate=refreshScratch;
            const auto revision=candidate.completedRevision;
            if(revision<completed || revision>accepted || candidate.acceptedRevision!=revision || candidate.pendingIntentCount ||
               !journal->consumedThrough(revision))return false;
            const auto encoded=encodeState(candidate,scratch);
            if(encoded.error!=StateError::None)return false;
            // Accepted later targets keep the visible mirror authoritative, but
            // a pending Capture can still advance its historical engine prefix
            // to the latest complete audio publication before that boundary.
            if(replay.revision && revision==replay.revision-1 && candidate.sample==replay.sample &&
               candidate.acceptedRevision==revision && !candidate.pendingIntentCount){
                replay.working=candidate.working;replay.controls=candidate.controls;replay.region=candidate.region;replay.slices=candidate.slices;
            }
            if(revision<barrier)return false;
            const auto newBase=encoded.size-stateHeaderBytes;
            auto& nextReplay=replayScratch;nextReplay=replay;
            if(replay.revision){
                nextReplay={};
                // Full targets have a publication barrier, so only scalar edits
                // can precede the next still-pending Capture at this point.
                auto prefixControls=candidate.controls;
                for(std::size_t i=0;i<journal->count();++i){const auto command=journal->pendingAt(i);if(!command)return false;
                    if(command->revision<=revision)continue;
                    if(command->kind==CommandKind::Capture){replayPrefix(nextReplay,candidate,command->revision);nextReplay.controls=prefixControls;break;}
                    if(command->kind==CommandKind::SetParameter)plugin::setParameter(prefixControls,command->parameter,command->value);
                }
            }
            for(std::size_t i=0;i<journal->count();++i) {
                const auto command=journal->pendingAt(i);if(!command)return false;
                if(command->revision<=revision)continue;
                if(fullTarget(command->kind))return false; // Superseded snapshot cannot undo an accepted target.
                if(command->kind==CommandKind::SetParameter &&
                   !plugin::setParameter(candidate.controls,command->parameter,command->value))return false;
            }
            if(!journal->acknowledgeAndRebase(revision,padding+newBase+(nextReplay.revision?replayReservation:0)))return false;
            basePayload=newBase;completed=revision;
            candidate.acceptedRevision=accepted;candidate.completedRevision=completed;
            candidate.working.completedRevision=completed;
            mirror=candidate;replay=nextReplay;return true;
        }
        return false;
    }
};
struct StateCoordinator::Ownership {
    std::mutex mutex;
    std::array<std::unique_ptr<Impl>,2> slots;
    std::uint64_t nextEpoch=1;
    // Host queries can precede the first callback. Publish committed PCM
    // availability independently of audio activation and saved media references.
    std::atomic<bool> playable{false};
    std::atomic<unsigned> audio{0},pending{0}; // pending index + 1; zero means none.
    unsigned desired=0;
    std::optional<SnapshotHandle> staged;
    const std::uint64_t capacity;
    Ownership(const PatchState& initial,std::uint64_t limit):capacity(limit){slots[0]=std::make_unique<Impl>(initial,limit);slots[0]->identity=nextEpoch;}
};
StateCoordinator::StateCoordinator(const PatchState& initial,std::uint64_t capacity)
    : owner(std::make_unique<Ownership>(initial,capacity)) {}
StateCoordinator::~StateCoordinator()=default;
Accepted StateCoordinator::setRegion(Region region){
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();
    if(!impl->valid || !impl->mirror.hasSample || impl->mirror.slices.revision==UINT64_MAX)return {};
    auto staged=impl->targetFromMirror();
    if(!equalSlices(staged.sample,region,staged.slices.requested,staged.slices))return {};
    staged.region=region;++staged.slices.revision;
    return impl->installLocked(staged,IntentKind::Install,{},CommandKind::SetRegion);
}
Accepted StateCoordinator::setSliceCount(std::uint32_t count){
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();
    if(!impl->valid || !impl->mirror.hasSample || impl->mirror.slices.revision==UINT64_MAX)return {};
    auto staged=impl->targetFromMirror();
    if(!equalSlices(staged.sample,staged.region,count,staged.slices))return {};
    ++staged.slices.revision;
    return impl->installLocked(staged,IntentKind::Install,{},CommandKind::SetSlices);
}
Accepted StateCoordinator::moveBoundary(unsigned index,std::uint64_t frame){
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();
    if(!impl->valid || !impl->mirror.hasSample || !index || index>=impl->mirror.slices.count || impl->mirror.slices.revision==UINT64_MAX)return {};
    auto staged=impl->targetFromMirror();
    staged.slices.boundaries[index]=std::clamp(frame,staged.slices.boundaries[index-1]+1,staged.slices.boundaries[index+1]-1);
    ++staged.slices.revision;
    return impl->installLocked(staged,IntentKind::Install,{},CommandKind::SetSlices);
}
Accepted StateCoordinator::edit(plugin::ParamId id,double value) {
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();
    if(!impl->valid || !plugin::toNormalized(id,value))return {};
    Command command;command.parameter=id;command.value=value;
    const auto revision=impl->journal->accept(command,ordinaryReservation);
    if(!revision)return {AcceptStatus::Busy,0};
    plugin::setParameter(impl->mirror.controls,id,value);
    impl->accepted=*revision;impl->mirror.acceptedRevision=*revision;
    return {AcceptStatus::Accepted,*revision};
}
Accepted StateCoordinator::install(const PatchState& source,IntentKind kind) {
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();
    return impl->installLocked(source,kind);
}
namespace {
bool applySettings(PatchState& patch,const PresetSettings& settings){
    if(!patch.hasSample || !plugin::validParameters(settings.controls) ||
       patch.slices.revision==UINT64_MAX ||
       !equalSlices(patch.sample,patch.region,settings.slices,patch.slices))return false;
    ++patch.slices.revision;
    auto controls=settings.controls;
    for(auto id:{plugin::ParameterId::OutputDb,plugin::ParameterId::Bypass}){
        auto index=*plugin::parameterIndex(static_cast<plugin::ParamId>(id));
        controls.values[index]=patch.controls.values[index];
    }
    patch.controls=controls;
    patch.presetName=settings.label;
    return true;
}
}
Accepted StateCoordinator::applyPreset(const PresetSettings& settings){
    std::lock_guard ownership(owner->mutex);
    auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);
    impl->refreshLocked();
    if(impl->replay.revision)return {AcceptStatus::Busy,0};
    auto& patch=impl->mediaTarget();
    if(!applySettings(patch,settings))return {};
    return impl->installLocked(patch,IntentKind::Install);
}
Accepted StateCoordinator::replaceSample(sample::Generation generation,const SampleIdentity& sample,
    const SourceProvenance& provenance,const MediaReference& media,const PresetSettings* settings) {
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();
    if(!impl->valid || !generation || !validSample(sample) || media.playable!=sample)return {};
    auto& patch=impl->mediaTarget();patch.hasSample=true;patch.sample=sample;patch.provenance=provenance;
    patch.media=media;patch.region={0,sample.frames};patch.captured={};
    if(settings){
        if(impl->replay.revision)return {AcceptStatus::Busy,0};
        if(!applySettings(patch,*settings))return {};
    }else{
        const bool fromDemo=impl->mirror.media.kind==ReferenceKind::FactoryDemo;
        const auto count=fromDemo?patch.slices.requested:16u;
        if(!fromDemo)patch.presetName={};
        if(!equalSlices(sample,patch.region,count,patch.slices))return {};
    }
    const auto result=impl->installLocked(patch,IntentKind::Install,generation);
    if(result.status==AcceptStatus::Accepted)owner->playable.store(true,std::memory_order_release);
    return result;
}
Accepted StateCoordinator::relinkSample(sample::Generation generation,const SampleIdentity& expected,const MediaReference& media,const MediaReference* expectedReference){
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();
    if(!impl->valid || !generation || !impl->mirror.hasSample || impl->mirror.sample!=expected || media.playable!=expected || (expectedReference && impl->mirror.media!=*expectedReference))return {};
    auto& patch=impl->mediaTarget();patch.media=media;
    // Only the external reference changes. Capture replay and the audio-owned
    // working engine retain their ordering and continuation across the handoff.
    const auto result=impl->installLocked(patch,IntentKind::Install,generation,CommandKind::RelinkAsset);
    if(result.status==AcceptStatus::Accepted)owner->playable.store(true,std::memory_order_release);
    return result;
}
Accepted StateCoordinator::captureIntent() {
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();if(!impl->valid || !impl->mirror.hasSample)return {};
    Command command;command.kind=CommandKind::Capture;
    // Covers worst-case newly present capture archive/geometry/controls plus its
    // compact pending wire entry, before the boundary can complete that capture.
    const bool first=!impl->replay.revision;
    if(first && !impl->journal->rebase(impl->padding+impl->basePayload+replayReservation))return {AcceptStatus::Busy,0};
    const auto revision=impl->journal->accept(command,captureReservation);
    if(!revision){if(first)impl->journal->rebase(impl->padding+impl->basePayload);return {AcceptStatus::Busy,0};}
    if(!impl->replay.revision)replayPrefix(impl->replay,impl->mirror,*revision);
    impl->accepted=*revision;impl->mirror.acceptedRevision=*revision;
    return {AcceptStatus::Accepted,*revision};
}
Accepted StateCoordinator::updateReference(const SampleIdentity& expected,const MediaReference& oldMedia,const MediaReference& media){
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();
    if(!impl->valid || !impl->mirror.hasSample || impl->mirror.sample!=expected || impl->mirror.media!=oldMedia || media.playable!=expected)return {};
    if(media==oldMedia)return {AcceptStatus::Accepted,impl->accepted};
    auto patch=std::make_unique<PatchState>();impl->targetFromMirror(*patch);patch->media=media;
    return impl->installLocked(*patch,IntentKind::Install,{},CommandKind::RelinkAsset);
}
Accepted StateCoordinator::captureStopped(){
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();
    if(!impl->valid || !impl->mirror.hasSample)return {};
    if(impl->accepted==UINT64_MAX)return {AcceptStatus::Busy,0};
    auto target=impl->targetFromMirror();capturePatch(target,impl->accepted+1);
    // The complete captured value exists immediately; normal save folds it as
    // an Install intent. Audio applies only the capture/restart baseline.
    target.acceptedRevision=target.completedRevision=target.working.completedRevision=impl->accepted+1;
    return impl->installLocked(target,IntentKind::Install,{},CommandKind::CaptureComplete);
}
Accepted StateCoordinator::resetToCapture(){
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();
    if(!impl->valid || !impl->mirror.captured.present)return {};
    auto target=impl->targetFromMirror();const auto& captured=target.captured;
    target.presetName={};
    target.controls=captured.controls;target.region=captured.region;target.slices=captured.slices;target.factoryScales=captured.factoryScales;
    target.working.engine=captured.restart;target.working.seedSequence=captured.seedSequence;target.working.actionOrdinal=captured.actionOrdinal;target.working.latestSeed=captured.latestSeed;
    target.working.beat={};target.working.beat.random=captured.beatRestart;
    resetBridge(target);
    if(impl->accepted==UINT64_MAX)return {AcceptStatus::Busy,0};
    const auto next=impl->accepted+1;
    target.acceptedRevision=target.completedRevision=target.working.completedRevision=next;
    target.supersededRevision=next-1;
    const auto encoded=encodeState(target,impl->scratch);if(encoded.error!=StateError::None)return {};
    const auto base=encoded.size-stateHeaderBytes;if(base>impl->capacity)return {};
    auto& staging=impl->staging;staging.patch=target;staging.engine=true;
    if(!stageEngine(target.working.engine,staging.working) || !stageEngine(target.captured.restart,staging.restart))return {};
    // One slot may be held by audio. The other always holds either the previous
    // unconsumed Reset (which we replace) or is free. Ordinary targets cannot
    // consume this reserved path.
    if(impl->publishedReset)impl->resets.discard(*impl->publishedReset);
    const auto handle=impl->resets.publish(staging);if(!handle)return {AcceptStatus::Busy,0};
    const auto revision=impl->journal->reserveSafetyRevision();
    if(!revision){impl->resets.discard(*handle);return {AcceptStatus::Busy,0};}
    impl->journal->cancelReservationsThrough(next-1);impl->journal->rebase(impl->padding+base);
    impl->basePayload=base;impl->accepted=impl->barrier=impl->resetRevision=next;impl->replay={};
    target.completedRevision=target.working.completedRevision=impl->completed;target.pendingResetRevision=next;
    impl->mirror=target;impl->publishedReset=handle;
    impl->latestReset.store((handle->epoch<<1)|handle->slot,std::memory_order_release);
    return {AcceptStatus::Accepted,next};
}
Accepted StateCoordinator::newPattern(){
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();if(!impl->valid)return {};
    auto target=impl->targetFromMirror();
    auto step=nextPatternSeed({target.working.seedSequence,target.working.actionOrdinal,target.working.latestSeed});if(!step)return {};
    // Staging is off audio, before admission. Busy leaves the private sequence
    // and all captured/working values unchanged.
    control::MarblesEngine engine;engine.init(step->seed);control::EngineSnapshot snapshot;engine.save(snapshot);
    target.working.engine={};target.working.engine.size=snapshot.size;std::copy_n(snapshot.bytes.begin(),snapshot.size,target.working.engine.bytes.begin());
    target.working.seedSequence=step->sequence;target.working.actionOrdinal=step->ordinal;target.working.latestSeed=step->seed;
    if(!target.captured.present && !impl->replay.revision)target.working.initialRestart=target.working.engine;
    target.working.beat={};target.working.beat.random=control::BeatScheduler::seeds(step->seed);
    if(!target.captured.present && !impl->replay.revision)target.working.initialBeat=target.working.beat.random;
    resetBridge(target);return impl->installLocked(target,IntentKind::NewPattern);
}
Accepted StateCoordinator::auditionIntent(unsigned slice){
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();
    if(!impl->valid || !impl->mirror.hasSample || slice>=impl->mirror.slices.count)return {};
    Command command;command.kind=CommandKind::Audition;command.value=slice;
    const auto revision=impl->journal->accept(command,ordinaryReservation);
    if(!revision)return {AcceptStatus::Busy,0};
    impl->accepted=*revision;impl->mirror.acceptedRevision=*revision;
    return {AcceptStatus::Accepted,*revision};
}
bool StateCoordinator::refresh() {
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);return impl->refreshLocked();
}
bool StateCoordinator::refreshPending() {
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);
    // Completed snapshots coalesce on the producer. Saves and edits always
    // consume the latest one themselves. Only outstanding revisions need
    // eager reconciliation, including Reset outside the ordinary journal.
    return impl->accepted!=impl->completed && impl->refreshLocked();
}
bool StateCoordinator::saveValues(PatchState& destination) {
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();return impl->exportValues(destination);
}
EncodedState StateCoordinator::save(std::span<std::uint8_t> destination) {
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);impl->refreshLocked();auto values=std::make_unique<PatchState>();
    if(!impl->exportValues(*values))return {};
    return encodeState(*values,destination);
}
std::uint64_t StateCoordinator::pendingCount() {
    std::lock_guard ownership(owner->mutex);auto* impl=owner->slots[owner->desired].get();
    std::lock_guard lock(impl->coordinator);return impl->valid ? impl->journal->count() : 0;
}
bool StateCoordinator::takeAudioCommand(AudioCommand& destination) noexcept {
    auto* impl=owner->slots[owner->audio.load(std::memory_order_relaxed)].get();
    if(!impl->valid)return false;
    Command command;if(!impl->journal->consume(command))return false;
    AudioCommand delivery;delivery.command=command;delivery.foldedOnRestore=command.foldedOnRestore;
    if(command.kind==CommandKind::Capture && command.stateTarget.epoch){
        const auto read=impl->replayStarts.acquire(command.stateTarget);if(!read)return false;
        delivery.target=&read->value->patch;delivery.targetHandle=read->handle;delivery.replayPrefix=true;
        delivery.workingEngine=&read->value->working;delivery.restartEngine=&read->value->restart;
    }else if(fullTarget(command.kind) && !command.foldedOnRestore) {
        const auto read=impl->targets.acquire(command.stateTarget);
        if(!read)return false; // Internal invariant failure; processor must suspend on missing target.
        delivery.target=&read->value->patch;delivery.targetHandle=read->handle;
        if(read->value->engine){delivery.workingEngine=&read->value->working;delivery.restartEngine=&read->value->restart;}
    }
    if(delivery.target){impl->readers.fetch_add(1,std::memory_order_relaxed);delivery.owner=impl;delivery.ownerEpoch=impl->identity;}
    destination=delivery;return true;
}
bool StateCoordinator::releaseAudioCommand(const AudioCommand& delivery) noexcept {
    if(!delivery.target)return true;
    // A held target prevents switching the active core. Compare its identity
    // before touching the token: an obsolete release must never dereference a
    // freed core, including when the allocator later reuses the same address.
    auto* impl=owner->slots[owner->audio.load(std::memory_order_relaxed)].get();
    if(delivery.owner!=impl || delivery.ownerEpoch!=impl->identity)return false;
    const bool released=delivery.safetyTarget?impl->resets.release(delivery.targetHandle):delivery.replayPrefix?impl->replayStarts.release(delivery.targetHandle):impl->targets.release(delivery.targetHandle);
    if(released)impl->readers.fetch_sub(1,std::memory_order_release);return released;
}
bool StateCoordinator::takeSafetyReset(AudioCommand& destination) noexcept {
    auto* impl=owner->slots[owner->audio.load(std::memory_order_relaxed)].get();
    if(!impl->valid)return false;
    // At most two attempts: replacing a Published target can race its acquire.
    // A failed acquire returns a safety marker so audio silences this callback
    // and retries the latest publication on the next one.
    bool observed=false;
    for(unsigned attempt=0;attempt<2;++attempt){
        const auto encoded=impl->latestReset.exchange(0,std::memory_order_acq_rel);
        if(!encoded)break;observed=true;
        if(auto read=impl->resets.acquire({std::uint32_t(encoded&1),encoded>>1})){
            destination={};destination.command.kind=CommandKind::Reset;destination.command.revision=read->value->patch.acceptedRevision;
            destination.target=&read->value->patch;destination.targetHandle=read->handle;destination.safetyTarget=true;
            destination.workingEngine=&read->value->working;destination.restartEngine=&read->value->restart;destination.owner=impl;destination.ownerEpoch=impl->identity;impl->readers.fetch_add(1,std::memory_order_relaxed);return true;
        }
    }
    if(observed){destination={};destination.command.kind=CommandKind::Reset;destination.safetyTarget=true;}
    return observed;
}
bool StateCoordinator::publishCompleted(const PatchState& source,control::ClockBridge* bridge) noexcept {
    auto* impl=owner->slots[owner->audio.load(std::memory_order_relaxed)].get();
    if(!impl->valid)return false;
    // Each complete patch includes all prior completed intents. Coalesce only
    // unread completed snapshots, so delayed polling cannot fill every slot
    // and strand the final block. A held reader keeps exclusive ownership;
    // discard then fails harmlessly and publication uses another free slot.
    const auto next=impl->snapshots.publishWith([&](Impl::PreparedTarget& slot) noexcept {
        slot.patch=source;
        slot.engine=bridge!=nullptr;
        if(bridge){
            bridge->captureWorking(slot.working);
            if(source.captured.present)slot.restart=bridge->restart();
        }
    });
    if(!next)return false;
    if(impl->publishedCompleted)impl->snapshots.discard(*impl->publishedCompleted);
    impl->publishedCompleted=next;
    return true;
}
std::optional<SnapshotHandle> StateCoordinator::stageRestoration(const PatchState& patch){
    std::lock_guard lock(owner->mutex);
    if(owner->staged || owner->pending.load(std::memory_order_acquire) || owner->nextEpoch==UINT64_MAX)return {};
    for(unsigned i=0;i<owner->slots.size();++i){
        if(owner->slots[i])continue;
        auto candidate=std::make_unique<Impl>(patch,owner->capacity);if(!candidate->valid)return {};
        candidate->identity=++owner->nextEpoch;owner->slots[i]=std::move(candidate);owner->staged=SnapshotHandle{i,owner->nextEpoch};return owner->staged;
    }
    return {};
}
bool StateCoordinator::commitRestoration(SnapshotHandle handle,sample::Generation generation){
    std::lock_guard lock(owner->mutex);
    if(!owner->staged || *owner->staged!=handle || handle.slot>=owner->slots.size())return false;
    owner->slots[handle.slot]->restoredGeneration=generation;owner->desired=handle.slot;owner->staged.reset();
    owner->playable.store(bool(generation),std::memory_order_release);
    owner->pending.store(handle.slot+1,std::memory_order_release);return true;
}
bool StateCoordinator::cancelRestoration(SnapshotHandle handle){
    std::lock_guard lock(owner->mutex);if(!owner->staged || *owner->staged!=handle)return false;
    owner->slots[handle.slot].reset();owner->staged.reset();return true;
}
void StateCoordinator::reclaimRestorations(void* context,void(*discardReady)(void*,sample::Generation)){
    std::lock_guard lock(owner->mutex);const auto audio=owner->audio.load(std::memory_order_acquire);
    for(unsigned i=0;i<owner->slots.size();++i){
        if(!owner->slots[i] || i==audio || i==owner->desired || (owner->staged && owner->staged->slot==i))continue;
        auto& core=*owner->slots[i];if(core.readers.load(std::memory_order_acquire))continue;
        // Superseded media commands may still own a Ready asset that audio
        // never activated. Only the worker may dispose of that generation.
        if(discardReady)for(unsigned n=0;n<core.journal->count();++n)if(auto command=core.journal->pendingAt(n))
            if(command->kind==CommandKind::ReplaceAsset || command->kind==CommandKind::RelinkAsset)discardReady(context,command->target);
        owner->slots[i].reset();
    }
}
bool StateCoordinator::hasPlayableSource() const noexcept {return owner->playable.load(std::memory_order_acquire);}
bool StateCoordinator::restorationPending() const noexcept {return owner->pending.load(std::memory_order_acquire)!=0;}
bool StateCoordinator::takeRestoration(AudioRestoration& result) noexcept {
    const auto* active=owner->slots[owner->audio.load(std::memory_order_relaxed)].get();
    if(active->readers.load(std::memory_order_relaxed))return false;
    const auto next=owner->pending.exchange(0,std::memory_order_acq_rel);if(!next)return false;
    auto& core=*owner->slots[next-1];result={&core.restored.patch,&core.restored.working,&core.restored.restart,core.restoredGeneration};
    owner->audio.store(next-1,std::memory_order_release);return true;
}
}
