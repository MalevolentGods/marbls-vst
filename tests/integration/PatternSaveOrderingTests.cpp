// SPDX-License-Identifier: AGPL-3.0-only
#include "PatternFixture.h"
#include "state/StateCoordinator.h"
#include "control/ClockBridge.h"
using namespace marbls;
namespace {
double rate(const plugin::ParameterValues& values){return values.values[*plugin::parameterIndex(0x100)];}
void boundedRoundTrip(const state::PatchState& value){auto bytes=test::encoded(value);REQUIRE(bytes.size()<=state::maxPayloadBytes+state::stateHeaderBytes);
    state::PatchState decoded;REQUIRE(state::decodeState(bytes,decoded)==state::StateError::None && decoded==value);}
}
int main(){int failures=0;
    failures+=test::run("stopped zero-channel flush applies New Pattern and Spread without latching a fault",[]{
        test::BoundaryProbe probe;
        test::PatternHost f;
        REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);
        f.process(128,false);
        const auto captured=f.save().captured;
        REQUIRE(captured.present);
        REQUIRE(f.host->processor().setProcessing(false)==Steinberg::kResultOk);
        const auto pattern=f.service->newPattern();
        REQUIRE(pattern.status==state::AcceptStatus::Accepted);
        auto& data=f.host->data();
        const auto stereo=data.outputs;
        Steinberg::Vst::AudioBusBuffers empty{};
        data.outputs=&empty;
        // A stale playing flag must not restart the transport during a flush.
        test::resetGuards();
        f.host->setProbe(&probe);
        f.process(0,true);
        REQUIRE(!f.service->editorTelemetry().playing);
        REQUIRE(f.service->editorTelemetry().completedRevision==pattern.revision);
        const auto spread=static_cast<plugin::ParamId>(plugin::ParameterId::Spread);
        constexpr double edits[]{.546452,.413118,.346452,.279785,.213118,.146452,.0797851,.0131185,0.};
        for(double value:edits)
            f.edit(spread,value);
        f.host->setProbe(nullptr);
        const auto guards=test::guardCounts();
        REQUIRE(guards.entries==1+std::size(edits) && guards.clean());
        data.outputs=stereo;
        REQUIRE(f.host->processor().setProcessing(true)==Steinberg::kResultOk);
        f.process(128,false);
        const auto saved=f.save();
        REQUIRE(!f.service->editorTelemetry().fault && saved.pendingIntentCount==0);
        REQUIRE(saved.captured==captured && saved.working.actionOrdinal==captured.actionOrdinal+1);
        REQUIRE(saved.controls.values[*plugin::parameterIndex(spread)]==0);
        REQUIRE(f.service->resetToCapture().status==state::AcceptStatus::Accepted);
        f.process(128,false);
        REQUIRE(f.save().controls==captured.controls);
    });
    failures+=test::run("stopped Capture and Reset fold accepted controls before any callback",[]{
        test::PatternHost f;auto engine=f.save().working.engine;
        auto first=f.service->edit(0x100,12);REQUIRE(first.status==state::AcceptStatus::Accepted);
        auto capture=f.service->capturePattern();REQUIRE(capture.status==state::AcceptStatus::Accepted && capture.revision>first.revision);
        auto saved=f.save();REQUIRE(saved.captured.present && rate(saved.captured.controls)==12 && saved.captured.restart==engine);boundedRoundTrip(saved);
        REQUIRE(f.service->edit(0x100,-24).status==state::AcceptStatus::Accepted);REQUIRE(f.service->resetToCapture().status==state::AcceptStatus::Accepted);
        auto reset=f.save();REQUIRE(rate(reset.controls)==12 && reset.captured==saved.captured && reset.working.engine==engine);
        for(unsigned i=0;i<20;++i)REQUIRE(f.save()==reset);boundedRoundTrip(reset);
    });
    failures+=test::run("running Capture records its prefix and excludes later edits at the boundary",[]{
        test::PatternHost f;f.edit(0x100,12);f.process(1);auto before=f.save();REQUIRE(before.working.bridge.partialCount==1);
        auto capture=f.service->capturePattern();REQUIRE(capture.status==state::AcceptStatus::Accepted);
        auto later=f.service->edit(0x100,-24);REQUIRE(later.status==state::AcceptStatus::Accepted && later.revision>capture.revision);
        auto pending=f.save();REQUIRE(!pending.captured.present && pending.pendingIntentCount==2 && rate(pending.controls)==-24);
        REQUIRE(pending.pendingIntents[0].kind==state::IntentKind::Capture && !pending.pendingIntents[0].folded);
        REQUIRE(pending.working.engine==before.working.engine && pending.working.bridge==before.working.bridge);boundedRoundTrip(pending);
        f.process(7);auto after=f.save();REQUIRE(after.captured.present && after.captured.revision==capture.revision);
        REQUIRE(rate(after.captured.controls)==12 && rate(after.controls)==-24 && after.pendingIntentCount==0);
    });
    failures+=test::run("New Pattern then stopped Capture then Reset preserve exact accepted order",[]{
        test::PatternHost f;auto action=f.service->newPattern();REQUIRE(action.status==state::AcceptStatus::Accepted);auto seeded=f.save();
        auto capture=f.service->capturePattern();REQUIRE(capture.status==state::AcceptStatus::Accepted && capture.revision>action.revision);
        auto captured=f.save();REQUIRE(captured.captured.restart==seeded.working.engine && captured.captured.latestSeed==seeded.working.latestSeed);
        REQUIRE(f.service->edit(0x100,24).status==state::AcceptStatus::Accepted);auto reset=f.service->resetToCapture();REQUIRE(reset.status==state::AcceptStatus::Accepted && reset.revision>capture.revision);
        auto saved=f.save();REQUIRE(saved.working.engine==seeded.working.engine && saved.controls==seeded.controls && saved.captured==captured.captured);boundedRoundTrip(saved);
        f.process(0,false);auto applied=f.save();REQUIRE(applied.working.engine==saved.working.engine && applied.captured==saved.captured && applied.controls==saved.controls);
    });
    failures+=test::run("saved pending Capture replays with its pre-edit context after codec round trip",[]{
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);
        auto capture=coordinator.captureIntent();REQUIRE(capture.status==state::AcceptStatus::Accepted);
        REQUIRE(coordinator.edit(0x100,-24).status==state::AcceptStatus::Accepted);state::PatchState saved;REQUIRE(coordinator.saveValues(saved));
        auto bytes=test::encoded(saved);state::PatchState decoded;REQUIRE(state::decodeState(bytes,decoded)==state::StateError::None);
        state::StateCoordinator reopened(decoded);state::AudioCommand item;REQUIRE(reopened.takeAudioCommand(item));
        REQUIRE(item.command.kind==state::CommandKind::Capture && !item.foldedOnRestore);
        // Runtime needs the prefix that existed when this capture was accepted.
        // The saved mirror already includes later accepted controls.
        REQUIRE(item.target && item.target->controls==initial.controls && item.target->region==initial.region && item.target->sample==initial.sample);
        REQUIRE(reopened.releaseAudioCommand(item));REQUIRE(reopened.takeAudioCommand(item));
        REQUIRE(item.command.kind==state::CommandKind::SetParameter && item.command.value==-24 && !item.foldedOnRestore);
        REQUIRE(reopened.releaseAudioCommand(item));
    });
    failures+=test::run("repeated pending-capture getState never claims unprocessed future audio",[]{
        test::PatternHost f;f.process(1);auto completed=f.save();REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);
        auto pending=f.save();auto bytes=test::encoded(pending);
        for(unsigned n=0;n<50;++n){auto current=f.save();REQUIRE(test::encoded(current)==bytes && current.working.engine==completed.working.engine && current.captured==completed.captured);}
        REQUIRE(f.service->patternStatus().pending && !f.service->patternStatus().available);
    });
    failures+=test::run("pending capture cannot resurrect old media after concurrent replacement",[]{
        test::PatternHost f;f.process(1);auto before=f.save();REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);
        test::OwnedWave replacement(7000,-3000,48000);test::import(f.service,replacement.path);
        f.process(0,false);auto after=f.save();REQUIRE(after.sample!=before.sample && !after.captured.present && !f.service->patternStatus().available && !f.service->patternStatus().pending);boundedRoundTrip(after);
        for(unsigned i=0;i<10;++i){f.process(128);REQUIRE(!f.save().captured.present);}
    });
    failures+=test::run("stale capture snapshots cannot supersede accepted replacement targets",[]{
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);REQUIRE(coordinator.captureIntent().status==state::AcceptStatus::Accepted);
        auto replacement=initial;replacement.sample.audio[0]^=7;replacement.media.playable=replacement.sample;replacement.captured={};
        auto accepted=coordinator.install(replacement);REQUIRE(accepted.status==state::AcceptStatus::Accepted);
        REQUIRE(coordinator.publishCompleted(initial));coordinator.refresh();state::PatchState saved;REQUIRE(coordinator.saveValues(saved));
        REQUIRE(saved.sample==replacement.sample && !saved.captured.present && saved.acceptedRevision==accepted.revision);boundedRoundTrip(saved);
    });
    failures+=test::run("every accepted capture reserves bounded save capacity before admission",[]{
        state::StateCoordinator coordinator(test::savedPatch());bool exhausted=false;unsigned accepted=0;
        for(unsigned i=0;i<40;++i){state::PatchState before;REQUIRE(coordinator.saveValues(before));auto result=coordinator.captureIntent();
            state::PatchState after;REQUIRE(coordinator.saveValues(after));boundedRoundTrip(after);
            if(result.status==state::AcceptStatus::Busy){REQUIRE(after==before);exhausted=true;break;}
            REQUIRE(result.status==state::AcceptStatus::Accepted);++accepted;}
        REQUIRE(exhausted && accepted>0 && accepted<=32);
    });
    failures+=test::run("Reset uses reserved safety delivery when all ordinary journal entries are occupied",[]{
        test::PatternHost f;REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);f.process(0,false);auto baseline=f.save();
        for(unsigned i=0;i<32;++i)REQUIRE(f.service->edit(0x100,double(i)).status==state::AcceptStatus::Accepted);
        auto reset=f.service->resetToCapture();REQUIRE(reset.status==state::AcceptStatus::Accepted);
        auto immediate=f.save();REQUIRE(immediate.controls==baseline.captured.controls && immediate.working.engine==baseline.captured.restart);boundedRoundTrip(immediate);
        test::BoundaryProbe probe;f.host->setProbe(&probe);test::resetGuards();f.process(0,false);REQUIRE(test::guardCounts().clean());f.host->setProbe(nullptr);
        auto applied=f.save();REQUIRE(applied.controls==baseline.captured.controls && applied.pendingIntentCount==0 && applied.completedRevision==reset.revision);
        REQUIRE(f.service->edit(0x100,-12).status==state::AcceptStatus::Accepted);f.process(0,false);REQUIRE(rate(f.save().controls)==-12);
    });
    failures+=test::run("New Pattern following a pending Capture retains the newly completed capture",[]{
        test::PatternHost f;f.process(1);auto before=f.save();
        auto capture=f.service->capturePattern();REQUIRE(capture.status==state::AcceptStatus::Accepted);
        auto action=f.service->newPattern();REQUIRE(action.status==state::AcceptStatus::Accepted && action.revision>capture.revision);auto pending=f.save();boundedRoundTrip(pending);
        control::ClockBridge oracle;REQUIRE(oracle.prepare(48000,before.working.latestSeed));oracle.start();
        for(unsigned frame=0;frame<7;++frame){control::HostControlSample input;input.ppq=frame*2./48000;input.beatsPerSample=2./48000;REQUIRE(oracle.advance(input));}
        state::GeneratorArchive expected;oracle.saveEngine(expected);
        f.process(6);auto after=f.save();REQUIRE(after.captured.present && after.captured.revision==capture.revision && after.captured.restart==expected);
        REQUIRE(after.working.latestSeed==pending.working.latestSeed && after.captured.latestSeed==before.working.latestSeed && after.pendingIntentCount==0);
        REQUIRE(pending.working.initialRestart==before.working.initialRestart && after.working.initialRestart==before.working.initialRestart);
    });
    failures+=test::run("pending replay preserves geometry targets and exact New Pattern staging",[]{
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);
        auto capture=coordinator.captureIntent();REQUIRE(capture.status==state::AcceptStatus::Accepted);
        REQUIRE(coordinator.setRegion({100,50000}).status==state::AcceptStatus::Accepted);
        REQUIRE(coordinator.newPattern().status==state::AcceptStatus::Accepted);state::PatchState saved;REQUIRE(coordinator.saveValues(saved));boundedRoundTrip(saved);
        REQUIRE(saved.replay.revision==capture.revision && saved.replay.working==initial.working && saved.replay.targetCount==2);
        auto bytes=test::encoded(saved);state::PatchState decoded;REQUIRE(state::decodeState(bytes,decoded)==state::StateError::None);
        state::StateCoordinator reopened(decoded);state::AudioCommand item;
        REQUIRE(reopened.takeAudioCommand(item) && item.replayPrefix && item.target->working==initial.working);REQUIRE(reopened.releaseAudioCommand(item));
        REQUIRE(reopened.takeAudioCommand(item) && item.command.kind==state::CommandKind::SetRegion && !item.foldedOnRestore && item.target->region==saved.region);REQUIRE(reopened.releaseAudioCommand(item));
        REQUIRE(reopened.takeAudioCommand(item) && item.command.kind==state::CommandKind::NewPattern && !item.foldedOnRestore && item.workingEngine);
        control::MarblesEngine engine;REQUIRE(engine.applyRuntime(*item.workingEngine));REQUIRE(test::coreArchive(engine)==saved.working.engine);
        REQUIRE(item.target->working.seedSequence==saved.working.seedSequence && item.target->working.actionOrdinal==saved.working.actionOrdinal);REQUIRE(reopened.releaseAudioCommand(item));
        decoded.replay.targets[0].revision++;REQUIRE(!state::validPatchValues(decoded));
    });
    failures+=test::run("partial Capture publication advances replay prefix without incorporating later controls",[]{
        test::PatternHost f;f.process(1);REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);
        REQUIRE(f.service->edit(0x100,24).status==state::AcceptStatus::Accepted);f.process(1);auto saved=f.save();
        REQUIRE(saved.replay.working==saved.working && rate(saved.replay.controls)==0 && rate(saved.controls)==24);boundedRoundTrip(saved);
    });
    failures+=test::run("successive pending Captures retain the correct prefix after the first acknowledgement",[]{
        test::PatternHost f;f.process(1);auto first=f.service->capturePattern();REQUIRE(first.status==state::AcceptStatus::Accepted);
        REQUIRE(f.service->edit(0x100,24).status==state::AcceptStatus::Accepted);auto second=f.service->capturePattern();REQUIRE(second.status==state::AcceptStatus::Accepted);
        f.process(6);auto saved=f.save();REQUIRE(saved.captured.revision==first.revision && saved.replay.revision==second.revision);
        REQUIRE(rate(saved.captured.controls)==0 && rate(saved.replay.controls)==24);boundedRoundTrip(saved);
        f.process(8);auto after=f.save();REQUIRE(after.captured.revision==second.revision && rate(after.captured.controls)==24 && !after.replay.revision);boundedRoundTrip(after);
    });
    failures+=test::run("repeated reserved Resets replace the latest publication while a reader is stalled",[]{
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);
        for(unsigned i=0;i<32;++i)REQUIRE(coordinator.edit(0x100,double(i)).status==state::AcceptStatus::Accepted);
        REQUIRE(coordinator.resetToCapture().status==state::AcceptStatus::Accepted);state::AudioCommand held;REQUIRE(coordinator.takeSafetyReset(held) && held.target);
        const auto heldRevision=held.command.revision;state::Accepted latest;
        for(unsigned i=0;i<100;++i){latest=coordinator.resetToCapture();REQUIRE(latest.status==state::AcceptStatus::Accepted);}
        REQUIRE(held.target->acceptedRevision==heldRevision);state::PatchState saved;REQUIRE(coordinator.saveValues(saved));boundedRoundTrip(saved);
        REQUIRE(saved.pendingResetRevision==latest.revision && saved.supersededRevision==latest.revision-1 && saved.pendingIntentCount==0);
        REQUIRE(coordinator.releaseAudioCommand(held));state::AudioCommand newest;REQUIRE(coordinator.takeSafetyReset(newest) && newest.target && newest.command.revision==latest.revision);REQUIRE(coordinator.releaseAudioCommand(newest));
    });
    failures+=test::run("reopened reserved Reset retains folded edits and New Pattern accepted afterward",[]{
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);
        REQUIRE(coordinator.resetToCapture().status==state::AcceptStatus::Accepted);REQUIRE(coordinator.edit(0x100,24).status==state::AcceptStatus::Accepted);
        REQUIRE(coordinator.newPattern().status==state::AcceptStatus::Accepted);state::PatchState saved;REQUIRE(coordinator.saveValues(saved));boundedRoundTrip(saved);
        auto bytes=test::encoded(saved);state::PatchState decoded;REQUIRE(state::decodeState(bytes,decoded)==state::StateError::None);
        state::StateCoordinator reopened(decoded);state::AudioCommand reset;REQUIRE(reopened.takeSafetyReset(reset) && reset.target && reset.workingEngine);
        REQUIRE(reset.target->controls==saved.controls && reset.target->working.engine==saved.working.engine);
        control::MarblesEngine engine;REQUIRE(engine.applyRuntime(*reset.workingEngine));REQUIRE(test::coreArchive(engine)==saved.working.engine);REQUIRE(reopened.releaseAudioCommand(reset));
        state::AudioCommand item;while(reopened.takeAudioCommand(item)){REQUIRE(item.foldedOnRestore && !item.target);REQUIRE(reopened.releaseAudioCommand(item));}
    });
    failures+=test::run("replacement cancels serialized Capture without an old-source replay target",[]{
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);REQUIRE(coordinator.captureIntent().status==state::AcceptStatus::Accepted);
        auto target=initial;target.sample.audio[0]^=1;target.media.playable=target.sample;target.captured={};REQUIRE(coordinator.install(target).status==state::AcceptStatus::Accepted);
        state::PatchState saved;REQUIRE(coordinator.saveValues(saved));boundedRoundTrip(saved);
        REQUIRE(!saved.replay.revision && saved.pendingIntents[0].kind==state::IntentKind::Cancelled);
        state::StateCoordinator reopened(saved);state::AudioCommand item;REQUIRE(reopened.takeAudioCommand(item) && item.command.kind==state::CommandKind::Cancelled && !item.target);REQUIRE(reopened.releaseAudioCommand(item));
    });
    failures+=test::run("replay reservation survives retirement of an earlier Capture",[]{
        auto initial=test::savedPatch();const auto capacity=test::encoded(initial).size()-state::stateHeaderBytes+sizeof(state::CaptureReplay)+2*65536+8192;
        state::StateCoordinator coordinator(initial,capacity);auto first=coordinator.captureIntent();REQUIRE(first.status==state::AcceptStatus::Accepted);
        REQUIRE(coordinator.captureIntent().status==state::AcceptStatus::Accepted);state::AudioCommand item;REQUIRE(coordinator.takeAudioCommand(item));REQUIRE(coordinator.releaseAudioCommand(item));
        auto completed=initial;completed.acceptedRevision=completed.completedRevision=completed.working.completedRevision=first.revision;
        REQUIRE(coordinator.publishCompleted(completed) && coordinator.refresh());
        for(unsigned i=0;i<32;++i)if(coordinator.captureIntent().status==state::AcceptStatus::Busy)break;
        state::PatchState saved;REQUIRE(coordinator.saveValues(saved));boundedRoundTrip(saved);state::StateCoordinator reopened(saved,capacity);
        state::PatchState retained;REQUIRE(reopened.saveValues(retained) && retained==saved);
    });
    failures+=test::run("saved Reset followed by replacement restores its final folded source without a capture",[]{
        auto initial=test::savedPatch();state::StateCoordinator coordinator(initial);REQUIRE(coordinator.resetToCapture().status==state::AcceptStatus::Accepted);
        auto target=initial;target.sample.audio[0]^=1;target.media.playable=target.sample;target.captured={};REQUIRE(coordinator.install(target).status==state::AcceptStatus::Accepted);
        state::PatchState saved;REQUIRE(coordinator.saveValues(saved));boundedRoundTrip(saved);state::StateCoordinator reopened(saved);
        state::AudioCommand item;REQUIRE(reopened.takeSafetyReset(item) && item.target && item.target->sample==target.sample && !item.target->captured.present);REQUIRE(reopened.releaseAudioCommand(item));
    });
    return failures?1:0;
}
