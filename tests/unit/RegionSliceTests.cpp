// SPDX-License-Identifier: AGPL-3.0-only
#include "StateFixture.h"
#include "PluginFixture.h"
#include "state/StateCoordinator.h"
#include "control/LaneMapping.h"
#include "dsp/VoicePool.h"
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
state::PatchState values(state::StateCoordinator& coordinator){state::PatchState result;REQUIRE(coordinator.saveValues(result));return result;}
void applyGeometry(state::StateCoordinator& coordinator,state::PatchState& runtime){
    state::AudioCommand command;REQUIRE(coordinator.takeAudioCommand(command) && command.target);
    REQUIRE(command.command.kind==state::CommandKind::SetRegion || command.command.kind==state::CommandKind::SetSlices);
    runtime.region=command.target->region;runtime.slices=command.target->slices;runtime.completedRevision=runtime.acceptedRevision=runtime.working.completedRevision=command.command.revision;
    runtime.pendingIntentCount=0;runtime.pendingIntents={};REQUIRE(coordinator.releaseAudioCommand(command));REQUIRE(coordinator.publishCompleted(runtime));REQUIRE(coordinator.refresh());
}
}
int main(int argc,char** argv){int failures=0;bool geometry=argc==1 || std::string_view(argv[1])=="geometry",audition=argc==1 || std::string_view(argv[1])=="audition";
    if(geometry){
    failures+=test::run("existing equal-slice arithmetic characterization and invalid-input preservation",[]{
        auto p=test::savedPatch();std::uint64_t seed=0x9e3779b97f4a7c15;
        for(unsigned run=0;run<4096;++run){seed=seed*6364136223846793005ull+1;auto begin=seed%p.sample.frames;seed=seed*6364136223846793005ull+1;
            auto end=begin+1+seed%(p.sample.frames-begin);auto requested=1+(seed>>20)%64;state::SliceMap slices;
            REQUIRE(state::equalSlices(p.sample,{begin,end},requested,slices));auto count=std::min<std::uint64_t>(requested,end-begin);REQUIRE(slices.count==count && slices.requested==requested);
            for(unsigned i=0;i<=count;++i)REQUIRE(slices.boundaries[i]==begin+std::uint64_t(i)*(end-begin)/count);
            REQUIRE(state::validGeometry(p.sample,{begin,end},slices));
        }
        auto before=p.slices;for(auto region:{state::Region{0,0},state::Region{5,4},state::Region{0,UINT64_MAX}})REQUIRE(!state::equalSlices(p.sample,region,16,p.slices) && p.slices==before);
        p.sample.frames=1;p.sample.rate=1;REQUIRE(state::equalSlices(p.sample,{0,1},64,p.slices));REQUIRE(p.slices.count==1 && p.slices.requested==64 && p.slices.boundaries[1]==1);
    });
    failures+=test::run("revisioned region changes preserve capture controls engine and source",[]{
        auto before=test::savedPatch();state::StateCoordinator coordinator(before);auto accepted=coordinator.setRegion({100,801});REQUIRE(accepted.status==state::AcceptStatus::Accepted);
        auto pending=values(coordinator);REQUIRE(pending.region==state::Region{100,801} && pending.slices.revision>before.slices.revision);
        REQUIRE(pending.sample==before.sample && pending.media==before.media && pending.captured==before.captured && pending.controls==before.controls && pending.working.engine==before.working.engine);
        auto bytes=test::encoded(pending);state::PatchState decoded;REQUIRE(state::decodeState(bytes,decoded)==state::StateError::None && decoded.region==pending.region);
        applyGeometry(coordinator,before);auto after=values(coordinator);REQUIRE(after.pendingIntentCount==0 && after.completedRevision==accepted.revision && after.region==pending.region);
    });
    failures+=test::run("requested slice count survives short regions and later expansion",[]{
        auto runtime=test::savedPatch();state::StateCoordinator coordinator(runtime);REQUIRE(coordinator.setSliceCount(64).status==state::AcceptStatus::Accepted);applyGeometry(coordinator,runtime);
        REQUIRE(coordinator.setRegion({200,203}).status==state::AcceptStatus::Accepted);applyGeometry(coordinator,runtime);
        REQUIRE(runtime.slices.count==3 && runtime.slices.requested==64);
        REQUIRE(coordinator.setRegion({200,1200}).status==state::AcceptStatus::Accepted);applyGeometry(coordinator,runtime);
        REQUIRE(runtime.slices.count==64 && runtime.slices.requested==64);
        for(unsigned i=0;i<=64;++i)REQUIRE(runtime.slices.boundaries[i]==200+1000ull*i/64);
    });
    failures+=test::run("interior boundary motion clamps without crossing and region rebuilds equal slices",[]{
        auto runtime=test::savedPatch();state::StateCoordinator coordinator(runtime);auto old=runtime.slices;
        REQUIRE(coordinator.moveBoundary(3,0).status==state::AcceptStatus::Accepted);applyGeometry(coordinator,runtime);
        REQUIRE(runtime.slices.boundaries[3]==old.boundaries[2]+1 && runtime.slices.boundaries[2]==old.boundaries[2]);
        REQUIRE(coordinator.moveBoundary(3,UINT64_MAX).status==state::AcceptStatus::Accepted);applyGeometry(coordinator,runtime);
        REQUIRE(runtime.slices.boundaries[3]==old.boundaries[4]-1 && state::validGeometry(runtime.sample,runtime.region,runtime.slices));
        REQUIRE(coordinator.setRegion({4,90000}).status==state::AcceptStatus::Accepted);applyGeometry(coordinator,runtime);
        for(unsigned i=0;i<=16;++i)REQUIRE(runtime.slices.boundaries[i]==4+89996ull*i/16);
    });
    failures+=test::run("invalid edits and occupied target slots preserve the entire accepted patch",[]{
        auto runtime=test::savedPatch();state::StateCoordinator coordinator(runtime);auto before=values(coordinator);
        for(auto region:{state::Region{0,0},state::Region{96000,96001},state::Region{9,8}}){REQUIRE(coordinator.setRegion(region).status==state::AcceptStatus::Invalid);REQUIRE(values(coordinator)==before);}
        for(unsigned count:{0u,65u,UINT32_MAX}){REQUIRE(coordinator.setSliceCount(count).status==state::AcceptStatus::Invalid);REQUIRE(values(coordinator)==before);}
        for(unsigned boundary:{0,16,65}){REQUIRE(coordinator.moveBoundary(boundary,30).status==state::AcceptStatus::Invalid);REQUIRE(values(coordinator)==before);}
        REQUIRE(coordinator.setRegion({3,70000}).status==state::AcceptStatus::Accepted);REQUIRE(coordinator.setSliceCount(8).status==state::AcceptStatus::Accepted);before=values(coordinator);
        REQUIRE(coordinator.setRegion({4,60000}).status==state::AcceptStatus::Busy && values(coordinator)==before);REQUIRE(coordinator.pendingCount()==2);
    });
    failures+=test::run("geometry revision overflow rejects without wrapping",[]{
        auto runtime=test::savedPatch();runtime.slices.revision=UINT64_MAX;state::StateCoordinator coordinator(runtime);auto before=values(coordinator);
        REQUIRE(coordinator.setRegion({4,90000}).status==state::AcceptStatus::Invalid && values(coordinator)==before);
        REQUIRE(coordinator.setSliceCount(8).status==state::AcceptStatus::Invalid && values(coordinator)==before);
    });
    failures+=test::run("geometry edits reserve expanded save payload before acceptance",[]{
        auto runtime=test::savedPatch();auto size=test::encoded(runtime).size()-state::stateHeaderBytes;
        state::StateCoordinator coordinator(runtime,size);auto before=values(coordinator);
        REQUIRE(coordinator.setSliceCount(64).status==state::AcceptStatus::Busy && values(coordinator)==before && coordinator.pendingCount()==0);
    });
    failures+=test::run("new source after a pending scalar edit retains the accepted control",[]{
        auto runtime=test::savedPatch();state::StateCoordinator coordinator(runtime);REQUIRE(coordinator.edit(0x202,-9).status==state::AcceptStatus::Accepted);
        auto next=runtime.sample;next.audio[0]=99;auto media=runtime.media;media.playable=next;
        REQUIRE(coordinator.replaceSample({1,2},next,runtime.provenance,media).status==state::AcceptStatus::Accepted);
        auto after=values(coordinator);REQUIRE(after.controls.values[*plugin::parameterIndex(0x202)]==-9 && after.sample==next && after.pendingIntentCount==2);
    });
    failures+=test::run("sounding voices retain their copied extent through accepted geometry edits",[]{
        auto runtime=test::savedPatch();sample::IntegerPlanes pcm;pcm[0].resize(96000,536870912);pcm[1].resize(96000,-268435456);
        sample::SampleAsset asset(runtime.sample,runtime.provenance,std::move(pcm));auto event=control::mapDefaultEvent(runtime,{0,1},1,{0,0,0});REQUIRE(event);
        dsp::VoicePool reference,edited;REQUIRE(reference.start(asset,*event,48000)==dsp::VoiceAdmission::Started && edited.start(asset,*event,48000)==dsp::VoiceAdmission::Started);
        state::StateCoordinator coordinator(runtime);REQUIRE(coordinator.setRegion({0,1}).status==state::AcceptStatus::Accepted);applyGeometry(coordinator,runtime);
        REQUIRE(event->end>runtime.region.end);for(unsigned frame=0;frame<7000;++frame)REQUIRE(reference.render()==edited.render());
    });}
    if(audition){
    failures+=test::run("accepted audition fits the shared journal and survives immediate save",[]{
        auto patch=test::savedPatch();state::StateCoordinator coordinator(patch);auto before=values(coordinator);
        REQUIRE(coordinator.auditionIntent(64).status==state::AcceptStatus::Invalid && values(coordinator)==before);
        for(unsigned i=0;i<32;++i)REQUIRE(coordinator.auditionIntent(i%16).status==state::AcceptStatus::Accepted);
        auto pending=values(coordinator);REQUIRE(pending.pendingIntentCount==32 && pending.working.engine==before.working.engine);
        REQUIRE(coordinator.auditionIntent(0).status==state::AcceptStatus::Busy && values(coordinator)==pending);
        state::PatchState restored;REQUIRE(state::decodeState(test::encoded(pending),restored)==state::StateError::None);
        state::StateCoordinator resumed(restored);state::AudioCommand command;
        for(unsigned i=0;i<32;++i){REQUIRE(resumed.takeAudioCommand(command) && command.command.kind==state::CommandKind::Audition && !command.foldedOnRestore && command.command.value==double(i%16));REQUIRE(resumed.releaseAudioCommand(command));}
        auto size=test::encoded(patch).size()-state::stateHeaderBytes;state::StateCoordinator tight(patch,size);
        REQUIRE(tight.auditionIntent(0).status==state::AcceptStatus::Busy && values(tight)==patch);
    });
    failures+=test::run("audition ignores random amounts and direction but copies lane two base controls",[]{
        auto patch=test::savedPatch();auto set=[&](plugin::LaneField field,double value){REQUIRE(plugin::setParameter(patch.controls,*plugin::laneParameter(1,field),value));};
        set(plugin::LaneField::Enabled,0);set(plugin::LaneField::Direction,1);set(plugin::LaneField::Transpose,7.37);set(plugin::LaneField::Length,.3);
        set(plugin::LaneField::PositionAmount,1);set(plugin::LaneField::PitchAmount,1);set(plugin::LaneField::LengthAmount,1);set(plugin::LaneField::ReverseAmount,1);set(plugin::LaneField::LevelDb,-9);set(plugin::LaneField::Pan,-.5);
        auto before=patch;auto event=control::auditionEvent(patch,{0,1},3,{false,0});REQUIRE(event && patch==before);
        REQUIRE(event->source==control::EventSource::Audition && event->lane==1 && event->slice==3 && !event->reverse && event->semitones==7.37 && event->levelDb==-9 && event->pan==-.5 && event->velocity==1);
        REQUIRE(event->begin==patch.slices.boundaries[3] && event->end==event->begin+1800);
    });
    failures+=test::run("audition eligibility is stopped transport and no MIDI voices",[]{
        auto patch=test::savedPatch();REQUIRE(control::auditionEvent(patch,{0,1},2,{false,0}));
        REQUIRE(!control::auditionEvent(patch,{0,1},2,{true,0}));REQUIRE(!control::auditionEvent(patch,{0,1},2,{false,1}));
        REQUIRE(!control::auditionEvent(patch,{0,1},patch.slices.count,{false,0}));patch.hasSample=false;REQUIRE(!control::auditionEvent(patch,{0,1},0,{false,0}));
    });
    for(bool paused:{false,true})failures+=test::run(paused?
        "audition survives a paused zero-channel flush without advancing the generator":
        "audition through actual SDK sounds while stopped without advancing generator",[paused]{
        auto* factory=GetPluginFactory();test::OwnedWave file;test::Vst3Harness host(*factory,test::processorClass());factory->release();auto service=test::session(host.component());test::import(service,file.path);
        host.prepare(48000,128,kSample32);auto context=test::context(0,48000,false);host.data().processContext=&context;REQUIRE(host.process(0)==kResultOk);
        AudioBusBuffers empty{};
        auto* stereo=host.data().outputs;
        if(paused){
            REQUIRE(host.processor().setProcessing(false)==kResultOk);
            host.data().outputs=&empty;
            // setProcessing clears transient timing. Publish the stopped clock
            // before measuring the audition's effect on generator state.
            REQUIRE(host.process(0)==kResultOk);
        }
        auto before=test::saved(host);
        REQUIRE(service->audition(2));REQUIRE(host.process(0)==kResultOk);auto pending=test::saved(host);
        if(paused){
            host.data().outputs=stereo;
            REQUIRE(host.processor().setProcessing(true)==kResultOk);
        }
        REQUIRE(pending.pendingIntentCount==1 && pending.working.engine==before.working.engine && pending.completedRevision==before.completedRevision);
        double sum=0;for(unsigned block=0;block<60;++block){REQUIRE(host.process(128)==kResultOk);sum+=test::energy(host,128);}
        auto after=test::saved(host);
        REQUIRE(sum>0);
        REQUIRE(after.pendingIntentCount==0);
        REQUIRE(after.working.engine==before.working.engine);
        REQUIRE(after.working.bridge==before.working.bridge);
        REQUIRE(after.captured==before.captured);
        context=test::context(0);REQUIRE(host.process(128)==kResultOk);REQUIRE(!service->audition(2));
    });}
    return failures?1:0;
}
