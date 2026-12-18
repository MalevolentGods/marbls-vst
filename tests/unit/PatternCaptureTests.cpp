// SPDX-License-Identifier: AGPL-3.0-only
#include "PatternFixture.h"
#include "state/StateCoordinator.h"
using namespace marbls;
int main(){int failures=0;
    failures+=test::run("Capture rejects an empty running instance without faulting audio",[]{
        auto* factory=GetPluginFactory();test::Vst3Harness host(*factory,test::processorClass());factory->release();host.prepare(48000,128,Steinberg::Vst::kSample64);
        auto service=test::session(host.component());auto transport=test::context(0);host.data().processContext=&transport;REQUIRE(host.process(0)==Steinberg::kResultOk);
        auto before=test::saved(host);REQUIRE(service->capturePattern().status==state::AcceptStatus::Invalid && test::saved(host)==before);
        REQUIRE(host.process(128)==Steinberg::kResultOk && test::energy(host,128)==0);
    });
    failures+=test::run("Reset is unavailable without a capture and cannot mutate the patch",[]{
        test::PatternHost f;auto before=f.save();REQUIRE(!before.captured.present);
        REQUIRE(f.service->resetToCapture().status==state::AcceptStatus::Invalid && f.save()==before);
        auto status=f.service->patternStatus();REQUIRE(!status.available && !status.pending);
    });
    failures+=test::run("stopped capture uses latest complete state without another callback",[]{
        test::PatternHost f;f.edit(0x107,1);f.edit(0x108,2);f.edit(0x105,.75);f.process(1024);f.process(0,false);auto before=f.save();
        auto accepted=f.service->capturePattern();REQUIRE(accepted.status==state::AcceptStatus::Accepted);auto after=f.save();const auto& capture=after.captured;
        REQUIRE(capture.present && capture.revision==accepted.revision && capture.sample==before.sample && capture.region==before.region && capture.slices==before.slices);
        REQUIRE(capture.controls==before.controls && capture.restart==before.working.engine && capture.factoryScales==before.factoryScales);
        REQUIRE(capture.seedSequence==before.working.seedSequence && capture.actionOrdinal==before.working.actionOrdinal && capture.latestSeed==before.working.latestSeed);
        REQUIRE(after.working.engine==before.working.engine && after.working.bridge==before.working.bridge && after.controls==before.controls);
        auto status=f.service->patternStatus();REQUIRE(status.available && !status.pending && status.revision==capture.revision);
    });
    failures+=test::run("running capture stays Pending until next complete native group",[]{
        test::PatternHost f;test::BoundaryProbe probe;f.host->setProbe(&probe);test::resetGuards();f.process(1);auto before=f.save();REQUIRE(before.working.bridge.partialCount==1);
        auto accepted=f.service->capturePattern();REQUIRE(accepted.status==state::AcceptStatus::Accepted);auto pending=f.save();auto status=f.service->patternStatus();
        REQUIRE(status.pending && !status.available && !pending.captured.present && pending.pendingIntentCount==1);
        unsigned advanced=0;state::PatchState after;
        do{f.process(1);++advanced;after=f.save();REQUIRE(advanced<=8);if(after.working.bridge.partialCount!=0)REQUIRE(!after.captured.present && f.service->patternStatus().pending);}while(!after.captured.present);
        REQUIRE(advanced==6 && after.working.bridge.nativeTick==5 && after.working.bridge.nextOrdinal==5 && after.working.bridge.partialCount==0);
        REQUIRE(after.captured.revision==accepted.revision && after.captured.restart==after.working.engine && after.captured.controls==before.controls);
        REQUIRE(after.working.bridge.delayCount>0 && after.pendingIntentCount==0 && !f.service->patternStatus().pending && f.service->patternStatus().available);
        REQUIRE(test::guardCounts().clean());f.host->setProbe(nullptr);
        // The captured archive retains every future t/X/Y decision, not only X used by audio.
        control::EngineSnapshot snapshot;snapshot.size=after.captured.restart.size;std::copy_n(after.captured.restart.bytes.begin(),snapshot.size,snapshot.bytes.begin());
        control::MarblesEngine a,b;REQUIRE(a.restore(snapshot));snapshot.size=after.working.engine.size;std::copy_n(after.working.engine.bytes.begin(),snapshot.size,snapshot.bytes.begin());REQUIRE(b.restore(snapshot));
        control::EngineParameters controls;controls.clock=1;controls.rate=40;control::EngineInput input;control::EngineOutput x,y;
        for(unsigned n=0;n<2048;++n){a.process(controls,input,x);b.process(controls,input,y);for(unsigned i=0;i<5;++i){for(unsigned c=0;c<4;++c)REQUIRE(x.volts[i][c]==y.volts[i][c]);for(unsigned c=0;c<3;++c)REQUIRE(x.gates[i][c]==y.gates[i][c] && x.noteGates[i][c]==y.noteGates[i][c]);}}
    });
    for(bool panic:{false,true})for(bool pendingFirst:{false,true})
        failures+=test::run("suspended Capture drains following edits: panic="+std::to_string(panic)+" pending="+std::to_string(pendingFirst),[&]{
            test::PatternHost f;f.process(512);f.process(1);
            state::Accepted capture;
            if(pendingFirst){capture=f.service->capturePattern();REQUIRE(capture.status==state::AcceptStatus::Accepted);f.process(1);REQUIRE(f.service->patternStatus().pending);}
            const auto before=f.save();
            Steinberg::Vst::ParameterChanges automation(1);Steinberg::int32 index=0;
            if(panic)f.service->panic();
            else {auto* queue=automation.addParameterData(0x205,index);REQUIRE(queue && queue->addPoint(0,1,index)==Steinberg::kResultOk);f.host->data().inputParameterChanges=&automation;}
            f.process(1);f.host->data().inputParameterChanges=nullptr;
            if(!pendingFirst){capture=f.service->capturePattern();REQUIRE(capture.status==state::AcceptStatus::Accepted);}
            auto edit=f.service->edit(0x100,12);REQUIRE(edit.status==state::AcceptStatus::Accepted);
            auto resume=f.service->edit(0x205,0);REQUIRE(resume.status==state::AcceptStatus::Accepted);
            test::BoundaryProbe probe;
            struct ResetProbe{test::Vst3Harness& h;~ResetProbe(){h.setProbe(nullptr);}} reset{*f.host};
            test::resetGuards();f.host->setProbe(&probe);f.process(0);f.host->setProbe(nullptr);
            REQUIRE(test::guardCounts().clean());const auto after=f.save();
            REQUIRE(!f.service->patternStatus().pending && after.captured.present && after.captured.revision==capture.revision);
            REQUIRE(after.captured.restart==before.working.engine && after.captured.controls.values[0]==before.controls.values[0]);
            REQUIRE(after.completedRevision==resume.revision && after.pendingIntentCount==0);
            REQUIRE(f.service->editorTelemetry().controls.values[*plugin::parameterIndex(0x205)]==0);
            REQUIRE(after.controls.values[0]==12 && !f.service->editorTelemetry().fault);
        });
    failures+=test::run("a queued bypass before Capture does not block a queued unbypass",[]{
        test::PatternHost f;f.process(512);const auto before=f.save();
        REQUIRE(f.service->edit(0x205,1).status==state::AcceptStatus::Accepted);
        auto capture=f.service->capturePattern();REQUIRE(capture.status==state::AcceptStatus::Accepted);
        auto resume=f.service->edit(0x205,0);REQUIRE(resume.status==state::AcceptStatus::Accepted);f.process(0);
        const auto after=f.save();REQUIRE(after.captured.revision==capture.revision && after.captured.restart==before.working.engine);
        REQUIRE(after.captured.controls.values[*plugin::parameterIndex(0x205)]==1 && after.controls.values[*plugin::parameterIndex(0x205)]==0);
        REQUIRE(after.completedRevision==resume.revision && !f.service->patternStatus().pending);
    });
    for(bool reinitialize:{false,true})
        failures+=test::run("pending Capture rejoins the next boundary after a clock reset: setup="+std::to_string(reinitialize),[&]{
            test::PatternHost f;f.process(48000);f.process(1);
            auto capture=f.service->capturePattern();REQUIRE(capture.status==state::AcceptStatus::Accepted);f.process(1);
            REQUIRE(f.service->patternStatus().pending);
            Steinberg::Vst::ParameterChanges automation(1);Steinberg::int32 index=0;
            if(reinitialize){f.host->prepare(48000,65536,Steinberg::Vst::kSample64);f.position=0;}
            else {
                auto* queue=automation.addParameterData(0x205,index);REQUIRE(queue);
                REQUIRE(queue->addPoint(0,1,index)==Steinberg::kResultOk && queue->addPoint(1,0,index)==Steinberg::kResultOk);
                f.host->data().inputParameterChanges=&automation;f.process(2);f.host->data().inputParameterChanges=nullptr;
            }
            f.process(16);const auto after=f.save();
            REQUIRE(!f.service->patternStatus().pending && after.captured.revision==capture.revision && after.pendingIntentCount==0);
        });
    failures+=test::run("Reset restores captured controls geometry and engine together",[]{
        test::PatternHost f;REQUIRE(f.service->setRegion({100,80000}).status==state::AcceptStatus::Accepted);f.process(0,false);
        REQUIRE(f.service->setSliceCount(7).status==state::AcceptStatus::Accepted);f.process(0,false);f.edit(0x100,12);f.edit(0x326,0.4);f.process(128);f.process(0,false);
        REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);f.process(0,false);auto captured=f.save();REQUIRE(captured.captured.present);
        REQUIRE(f.service->setRegion({0,48000}).status==state::AcceptStatus::Accepted);f.process(0,false);f.edit(0x100,-24);f.edit(0x326,1);f.edit(0x202,-3);f.process(512);f.process(0,false);
        auto reset=f.service->resetToCapture();REQUIRE(reset.status==state::AcceptStatus::Accepted);auto immediate=f.save();
        REQUIRE(immediate.controls==captured.captured.controls && immediate.region==captured.captured.region && immediate.slices==captured.captured.slices && immediate.working.engine==captured.captured.restart);
        f.process(0,false);auto applied=f.save();REQUIRE(applied.captured==captured.captured && applied.controls==captured.captured.controls && applied.working.engine==captured.captured.restart);
        REQUIRE(applied.working.seedSequence==captured.captured.seedSequence && applied.working.actionOrdinal==captured.captured.actionOrdinal && applied.working.latestSeed==captured.captured.latestSeed);
        REQUIRE(applied.working.bridge.hostSample==0 && applied.working.bridge.delayCount==0);
    });
    failures+=test::run("Repeatable transport uses captured engine but retains current controls",[]{
        test::PatternHost f;f.process(512);f.process(0,false);REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);f.process(0,false);auto baseline=f.save();
        f.edit(0x100,-18);f.edit(0x325,7.37);auto controls=f.save().controls;f.position=240000;f.process(0,true);auto started=f.save();
        REQUIRE(started.controls==controls && started.captured==baseline.captured && started.working.engine==test::rebased(baseline.captured.restart));
        REQUIRE(started.working.bridge.hostSample==0 && started.working.bridge.partialCount==0);
    });
    failures+=test::run("successful sample replacement invalidates capture but rejected import retains it",[]{
        test::PatternHost f;REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);f.process(0,false);auto before=f.save();
        auto id=f.service->requestImport("/tmp/marbls-intentionally-missing-capture-source");REQUIRE(id);auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while(f.service->importStatus().stage!=sample::ImportStage::Failed){REQUIRE(std::chrono::steady_clock::now()<deadline);std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        REQUIRE(f.save()==before);test::OwnedWave replacement(4096,8192,48000);test::import(f.service,replacement.path);f.process(0,false);auto after=f.save();
        REQUIRE(after.sample!=before.sample && !after.captured.present && !f.service->patternStatus().available && f.service->resetToCapture().status==state::AcceptStatus::Invalid);
    });
    failures+=test::run("identity-preserving reference value transitions retain capture",[]{
        auto patch=test::savedPatch();for(auto kind:{state::ReferenceKind::ExternalFile,state::ReferenceKind::ProjectRelative}){
            state::StateCoordinator coordinator(patch);auto target=patch;target.media.kind=kind;target.media.location.set(kind==state::ReferenceKind::ExternalFile?"/owned/relinked.wav":"Samples/MARBLS/collected.wav");target.media.referencedFile[0]^=1;
            REQUIRE(coordinator.install(target).status==state::AcceptStatus::Accepted);state::PatchState saved;REQUIRE(coordinator.saveValues(saved));
            REQUIRE(saved.captured==patch.captured && saved.sample==patch.sample && saved.working.engine==patch.working.engine && saved.region==patch.region && saved.slices==patch.slices);
        }
    });
    return failures?1:0;
}
