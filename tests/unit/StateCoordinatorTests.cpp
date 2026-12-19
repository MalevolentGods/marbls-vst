// SPDX-License-Identifier: AGPL-3.0-only
#include "StateFixture.h"
#include "control/ClockBridge.h"
#include "state/StateCoordinator.h"
using namespace marbls;
namespace {
void applyTestCommand(state::PatchState& runtime,const state::AudioCommand& delivery) {
    if(delivery.target) runtime=*delivery.target;
    else if(delivery.command.kind==state::CommandKind::SetParameter)
        REQUIRE(plugin::setParameter(runtime.controls,delivery.command.parameter,delivery.command.value));
    // This test actor only acknowledges Capture; actual capture semantics are US3.
    runtime.acceptedRevision=runtime.completedRevision=runtime.working.completedRevision=delivery.command.revision;
    runtime.pendingIntentCount=0;runtime.pendingIntents={};
}
double output(const state::PatchState& patch) {return patch.controls.values[plugin::parameterIndex(0x202).value()];}
}
int main() {
    int result=0;
    result |= test::run("owned slots retain stalled reader data and reject ABA", [] {
        state::SnapshotSlots<std::array<std::uint64_t,4>> slots;
        const std::array<std::uint64_t,4> first{1,2,3,4};
        auto a=slots.publish(first);REQUIRE(a);auto reader=slots.acquire(*a);REQUIRE(reader && *reader->value==first);
        auto b=slots.publish({5,6,7,8});auto c=slots.publish({9,10,11,12});REQUIRE(b && c);
        REQUIRE(!slots.publish({13,14,15,16}));REQUIRE(*reader->value==first);
        REQUIRE(slots.release(*a));REQUIRE(!slots.release(*a));
        auto d=slots.publish({13,14,15,16});REQUIRE(d && d->slot==a->slot && d->epoch>a->epoch);
        REQUIRE(!slots.acquire(*a));auto latest=slots.acquireLatest();REQUIRE(latest && latest->handle==*d);
        REQUIRE(slots.release(latest->handle));REQUIRE(slots.discard(*b));REQUIRE(slots.discard(*c));
    });
    result |= test::run("native publication owns distinct working and capture states until immediate save", [] {
        auto patch=test::savedPatch();
        state::StateCoordinator coordinator(patch);
        control::ClockBridge bridge;
        REQUIRE(bridge.prepare(48000,73));
        bridge.start();
        control::HostControlSample input;
        input.beatsPerSample=2./48000;
        for(unsigned frame=0;frame<7;++frame)REQUIRE(bridge.advance(input));
        control::BridgeContinuation capture;
        bridge.capture(capture);
        REQUIRE(bridge.setRestart(capture.engine));
        state::GeneratorArchive restart,working;
        bridge.saveEngine(restart);
        // No wire bytes in the producer's patch. Coalesce multiple blocks,
        // then change the live engine again without publishing it.
        patch.working.engine={};
        patch.captured.restart={};
        for(unsigned block=0;block<8;++block){
            for(unsigned frame=0;frame<128;++frame)REQUIRE(bridge.advance(input));
            patch.working.bridge=bridge.clock();
            REQUIRE(coordinator.publishCompleted(patch,&bridge));
        }
        bridge.saveEngine(working);
        REQUIRE(working!=restart);
        REQUIRE(bridge.prepare(48000,99));
        state::PatchState saved;
        REQUIRE(coordinator.saveValues(saved));
        patch.working.engine=working;
        patch.captured.restart=restart;
        REQUIRE(test::encoded(saved)==test::encoded(patch));
        REQUIRE(coordinator.resetToCapture().status==state::AcceptStatus::Accepted);
        REQUIRE(coordinator.saveValues(saved));
        REQUIRE(saved.working.engine==restart && saved.captured.restart==restart);
    });
    result |= test::run("worker refresh waits for pending revisions while immediate saves see automation", [] {
        auto block=test::savedPatch();
        state::StateCoordinator coordinator(block);
        for(unsigned frame=1;frame<=64;++frame){
            REQUIRE(plugin::setParameter(block.controls,0x202,-double(frame%60)));
            REQUIRE(coordinator.publishCompleted(block));
            REQUIRE(!coordinator.refreshPending());
        }
        state::PatchState saved;
        REQUIRE(coordinator.saveValues(saved) && output(saved)==-4);
        const auto edit=coordinator.edit(0x202,-30);
        REQUIRE(edit.status==state::AcceptStatus::Accepted);
        state::AudioCommand command;
        REQUIRE(coordinator.takeAudioCommand(command));
        REQUIRE(coordinator.releaseAudioCommand(command));
        REQUIRE(plugin::setParameter(block.controls,0x202,-30));
        block.acceptedRevision=block.completedRevision=block.working.completedRevision=edit.revision;
        REQUIRE(coordinator.publishCompleted(block));
        REQUIRE(coordinator.refreshPending());
        REQUIRE(!coordinator.pendingCount() && coordinator.saveValues(saved));
        REQUIRE(output(saved)==-30 && saved.completedRevision==edit.revision);
        REQUIRE(coordinator.publishCompleted(block));
        REQUIRE(!coordinator.refreshPending());
    });
    result |= test::run("immediate edit save does not need an audio callback", [] {
        const auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);
        auto accepted=coordinator.edit(0x202,-30);REQUIRE(accepted.status==state::AcceptStatus::Accepted && accepted.revision==8);
        state::PatchState saved;REQUIRE(coordinator.saveValues(saved));REQUIRE(output(saved)==-30);
        REQUIRE(saved.acceptedRevision==8 && saved.completedRevision==7 && saved.working.bridge==initial.working.bridge);
        REQUIRE(saved.pendingIntentCount==1 && saved.pendingIntents[0].revision==8 && saved.pendingIntents[0].folded);
        std::vector<std::uint8_t> bytes(state::maxPayloadBytes+20);const auto encoded=coordinator.save(bytes);
        REQUIRE(encoded.error==state::StateError::None);bytes.resize(encoded.size);state::PatchState restored;
        REQUIRE(state::decodeState(bytes,restored)==state::StateError::None && restored==saved);
        REQUIRE(coordinator.edit(0x202,1).status==state::AcceptStatus::Invalid);
        state::PatchState retained;REQUIRE(coordinator.saveValues(retained));REQUIRE(retained==saved);
    });
    result |= test::run("accepted complete targets beat stale audio publication", [] {
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);
        REQUIRE(coordinator.edit(0x202,-30).status==state::AcceptStatus::Accepted);
        auto target=initial;target.sample.audio[0]=99;target.media.playable=target.sample;target.captured.sample=target.sample;
        REQUIRE(plugin::setParameter(target.controls,0x202,-24));
        auto accepted=coordinator.install(target);REQUIRE(accepted.status==state::AcceptStatus::Accepted && accepted.revision==9);
        REQUIRE(coordinator.publishCompleted(initial));REQUIRE(!coordinator.refresh());
        state::PatchState saved;REQUIRE(coordinator.saveValues(saved));REQUIRE(saved.sample==target.sample && output(saved)==-24);
        REQUIRE(saved.pendingIntentCount==2 && coordinator.pendingCount()==2);
        state::StateCoordinator reopened(saved);auto ready=saved;
        state::AudioCommand folded;
        while(reopened.takeAudioCommand(folded)) {
            REQUIRE(folded.foldedOnRestore && !folded.target);
            // The saved complete target already includes these accepted changes.
            ready.acceptedRevision=ready.completedRevision=ready.working.completedRevision=folded.command.revision;
            ready.pendingIntentCount=0;ready.pendingIntents={};
            REQUIRE(reopened.releaseAudioCommand(folded));REQUIRE(output(ready)==-24 && ready.sample==target.sample);
        }
        REQUIRE(reopened.publishCompleted(ready));REQUIRE(reopened.refresh());
        state::PatchState reopenedSave;REQUIRE(reopened.saveValues(reopenedSave));REQUIRE(reopenedSave.pendingIntentCount==0);
        auto runtime=initial;state::AudioCommand delivery;
        while(coordinator.takeAudioCommand(delivery)) {applyTestCommand(runtime,delivery);REQUIRE(coordinator.releaseAudioCommand(delivery));}
        REQUIRE(coordinator.publishCompleted(runtime));REQUIRE(coordinator.refresh());
        REQUIRE(coordinator.saveValues(saved));REQUIRE(saved.completedRevision==9 && saved.pendingIntentCount==0);
        REQUIRE(coordinator.pendingCount()==0 && saved.sample==target.sample && output(saved)==-24);
        REQUIRE(!coordinator.refresh()); // No duplicate acknowledgement.
    });
    result |= test::run("pending capture survives stopped save and reopen", [] {
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);
        REQUIRE(coordinator.captureIntent().status==state::AcceptStatus::Accepted);
        state::PatchState saved;REQUIRE(coordinator.saveValues(saved));
        REQUIRE(saved.captured==initial.captured && saved.working==initial.working);
        REQUIRE(saved.pendingIntentCount==1 && saved.pendingIntents[0].kind==state::IntentKind::Capture && !saved.pendingIntents[0].folded);
        auto bytes=test::encoded(saved);state::PatchState restored;REQUIRE(state::decodeState(bytes,restored)==state::StateError::None);
        state::StateCoordinator reopened(restored);state::PatchState retained;REQUIRE(reopened.saveValues(retained));REQUIRE(retained==saved);
    });
    result |= test::run("full queues and save reservation exhaustion are transactional", [] {
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);
        for(unsigned i=0;i<32;++i)REQUIRE(coordinator.edit(0x100,double(i)).status==state::AcceptStatus::Accepted);
        state::PatchState saved;REQUIRE(coordinator.saveValues(saved));
        REQUIRE(coordinator.edit(0x100,33).status==state::AcceptStatus::Busy);
        state::PatchState after;REQUIRE(coordinator.saveValues(after));REQUIRE(after==saved && coordinator.pendingCount()==32);
        const auto base=test::encoded(initial).size()-20;
        state::StateCoordinator constrained(initial,base+64);
        REQUIRE(constrained.edit(0x202,-25).status==state::AcceptStatus::Accepted);
        REQUIRE(constrained.edit(0x202,-26).status==state::AcceptStatus::Busy);
        REQUIRE(constrained.saveValues(after));REQUIRE(output(after)==-25 && after.pendingIntentCount==1);
        REQUIRE(base+64<=state::maxPayloadBytes); // Same production 1 MiB ceiling with reduced free headroom.
    });
    result |= test::run("target slots cannot be overwritten while audio holds them", [] {
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);
        REQUIRE(coordinator.install(initial,state::IntentKind::Reset).status==state::AcceptStatus::Accepted);
        state::AudioCommand held;REQUIRE(coordinator.takeAudioCommand(held));REQUIRE(held.target);
        const auto prior=*held.target;
        auto target=initial;target.working.latestSeed=99;
        REQUIRE(coordinator.install(target,state::IntentKind::NewPattern).status==state::AcceptStatus::Accepted);
        target.working.latestSeed=100;REQUIRE(coordinator.install(target).status==state::AcceptStatus::Busy);
        REQUIRE(*held.target==prior);REQUIRE(coordinator.releaseAudioCommand(held));
        REQUIRE(coordinator.install(target).status==state::AcceptStatus::Accepted);
        REQUIRE(!coordinator.releaseAudioCommand(held));
    });
    result |= test::run("pending intent wire values are bounded and preserved", [] {
        auto p=test::savedPatch();p.acceptedRevision=8;p.pendingIntentCount=1;
        p.pendingIntents[0]={8,state::IntentKind::Capture,0,0,0,false};
        auto bytes=test::encoded(p);state::PatchState decoded;
        REQUIRE(bytes.size()==test::encoded(test::savedPatch()).size()+state::pendingIntentWireBytes);
        REQUIRE(state::decodeState(bytes,decoded)==state::StateError::None && decoded==p);
        p.pendingIntentCount=33;REQUIRE(!state::validPatchValues(p));
        p.pendingIntentCount=1;p.pendingIntents[0].revision=7;REQUIRE(!state::validPatchValues(p));
        p.pendingIntents[0].revision=8;p.pendingIntents[0].kind=state::IntentKind(99);REQUIRE(!state::validPatchValues(p));
    });
    result |= test::run("older same-revision snapshot epochs cannot rewind the mirror", [] {
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);
        auto frame=initial;
        for(auto tick:{2010ull,2020ull,2030ull}) {frame.working.bridge.nativeTick=tick;REQUIRE(coordinator.publishCompleted(frame));}
        REQUIRE(coordinator.refresh());state::PatchState saved;REQUIRE(coordinator.saveValues(saved));
        REQUIRE(saved.working.bridge.nativeTick==2030);REQUIRE(!coordinator.refresh());
        REQUIRE(coordinator.saveValues(saved));REQUIRE(saved.working.bridge.nativeTick==2030);
        REQUIRE(coordinator.edit(0x202,-24).status==state::AcceptStatus::Accepted);
        frame=initial;frame.acceptedRevision=frame.completedRevision=frame.working.completedRevision=8;
        REQUIRE(coordinator.publishCompleted(frame));REQUIRE(!coordinator.refresh()); // Revision was never consumed.
        REQUIRE(coordinator.pendingCount()==1);REQUIRE(coordinator.saveValues(saved));REQUIRE(output(saved)==-24);
    });
    for(bool capture:{false,true}) result |= test::run(capture ? "stopped Capture uses the final completed block after delayed polling" : "save uses the final completed block after delayed polling", [capture] {
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);auto frame=initial;
        control::MarblesEngine engine;control::EngineParameters parameters;parameters.clock=1;parameters.rate=30;
        control::EngineInput input;control::EngineOutput output;engine.init(0x12345678);
        for(unsigned block=1;block<=64;++block){
            for(unsigned tick=0;tick<16;++tick)engine.process(parameters,input,output);
            frame.working.engine=test::coreArchive(engine);
            frame.working.bridge.nativeTick=2000+16*block;frame.working.bridge.hostSample=3000+24*block;
            coordinator.publishCompleted(frame);
        }
        // No worker poll or extra audio callback may be needed after the last block.
        if(capture)REQUIRE(coordinator.captureStopped().status==state::AcceptStatus::Accepted);
        state::PatchState saved;REQUIRE(coordinator.saveValues(saved));
        REQUIRE(saved.working.engine==frame.working.engine);
        REQUIRE(saved.working.bridge.nativeTick==frame.working.bridge.nativeTick);
        REQUIRE(saved.working.bridge.hostSample==frame.working.bridge.hostSample);
        if(capture)REQUIRE(saved.captured.restart==frame.working.engine);
    });
    result |= test::run("unconsumed publication cannot alter a pending Capture replay prefix", [] {
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);
        auto edit=coordinator.edit(0x100,12);REQUIRE(edit.status==state::AcceptStatus::Accepted);
        REQUIRE(coordinator.captureIntent().status==state::AcceptStatus::Accepted);state::PatchState before;REQUIRE(coordinator.saveValues(before));
        auto stale=initial;stale.acceptedRevision=stale.completedRevision=stale.working.completedRevision=edit.revision;
        REQUIRE(coordinator.publishCompleted(stale));REQUIRE(!coordinator.refresh());state::PatchState after;REQUIRE(coordinator.saveValues(after));REQUIRE(after==before);
    });
    result |= test::run("transactional restoration retains readers and rejects obsolete releases across core reuse", [] {
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);
        REQUIRE(coordinator.install(initial).status==state::AcceptStatus::Accepted);
        state::AudioCommand held;REQUIRE(coordinator.takeAudioCommand(held) && held.target);
        auto loaded=initial;REQUIRE(plugin::setParameter(loaded.controls,0x202,-36));
        auto ticket=coordinator.stageRestoration(loaded);REQUIRE(ticket);
        state::PatchState saved;REQUIRE(coordinator.saveValues(saved) && output(saved)!=-36);
        REQUIRE(coordinator.commitRestoration(*ticket,{}));REQUIRE(coordinator.saveValues(saved) && saved==loaded);
        state::AudioRestoration next;REQUIRE(!coordinator.takeRestoration(next));
        REQUIRE(coordinator.restorationPending());REQUIRE(coordinator.releaseAudioCommand(held));
        REQUIRE(coordinator.takeRestoration(next) && *next.patch==loaded);
        coordinator.reclaimRestorations(nullptr,nullptr);REQUIRE(!coordinator.releaseAudioCommand(held));
        for(unsigned i=0;i<8;++i){
            auto cancelled=coordinator.stageRestoration(initial);REQUIRE(cancelled);REQUIRE(coordinator.cancelRestoration(*cancelled));
            REQUIRE(!coordinator.commitRestoration(*cancelled,{}));REQUIRE(coordinator.saveValues(saved) && saved==loaded);
            auto replacement=coordinator.stageRestoration(loaded);REQUIRE(replacement);REQUIRE(coordinator.commitRestoration(*replacement,{}));
            REQUIRE(coordinator.takeRestoration(next));coordinator.reclaimRestorations(nullptr,nullptr);
            REQUIRE(!coordinator.releaseAudioCommand(held));
        }
    });
    return result;
}
