// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginFixture.h"
#include "PortableFixture.h"
#include "plugin/Vst3Processor.h"
#include <CommonCrypto/CommonDigest.h>
#include <iomanip>
#include <sstream>
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
namespace fs=std::filesystem;
std::string digest(std::span<const std::byte> bytes){std::array<unsigned char,32> value{};CC_SHA256(bytes.data(),CC_LONG(bytes.size()),value.data());
    std::ostringstream result;for(auto b:value)result<<std::hex<<std::setw(2)<<std::setfill('0')<<unsigned(b);return result.str();}
std::string identity(const state::Digest& value){std::ostringstream result;for(auto b:value)result<<std::hex<<std::setw(2)<<std::setfill('0')<<unsigned(b);return result.str();}
std::string fileHash(const fs::path& path){return digest(test::portable::read(path));}
void writeState(const fs::path& path,const state::PatchState& patch){auto bytes=test::encoded(patch);test::portable::write(path,{reinterpret_cast<const std::byte*>(bytes.data()),bytes.size()});}
struct Host {
    std::unique_ptr<test::Vst3Harness> instance;std::shared_ptr<plugin::PluginSession> service;bool prepared=false;
    Host(){auto component=owned(new plugin::Vst3Processor);instance=std::make_unique<test::Vst3Harness>(component);service=test::session(instance->component());}
    void prepare(){if(!prepared){instance->prepare(48000,65536,kSample64);prepared=true;}}
    void process(unsigned frames,std::uint64_t position=0,bool playing=false){prepare();auto c=test::context(position,48000,playing);instance->data().processContext=&c;
        REQUIRE(instance->process(frames)==kResultOk);instance->data().processContext=nullptr;}
    state::PatchState patch(){return test::saved(*instance);}
    void load(const state::PatchState& value){auto bytes=test::encoded(value);MemoryStream stream(bytes.data(),bytes.size());REQUIRE(instance->component().setState(&stream)==kResultOk);}
    void loadFile(const fs::path& path){auto bytes=test::portable::read(path);MemoryStream stream(bytes.data(),bytes.size());REQUIRE(instance->component().setState(&stream)==kResultOk);}
    sample::ImportTelemetry ready(std::uint64_t request){REQUIRE(request);const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(30);
        for(;;){auto status=service->importStatus();REQUIRE(status.request==request);
            if(status.stage==sample::ImportStage::Ready)return status;
            if(status.stage==sample::ImportStage::Failed || status.stage==sample::ImportStage::Cancelled || status.stage==sample::ImportStage::TimedOut)std::cerr<<status.status.message<<'\n';
            REQUIRE(status.stage!=sample::ImportStage::Failed && status.stage!=sample::ImportStage::Cancelled && status.stage!=sample::ImportStage::TimedOut);
            REQUIRE(std::chrono::steady_clock::now()<until);std::this_thread::sleep_for(std::chrono::milliseconds(1));}}
    void edit(plugin::ParamId id,double value){REQUIRE(service->edit(id,value).status==state::AcceptStatus::Accepted);process(0);}
};
void configure(Host& h,const fs::path& source,unsigned trial){h.ready(h.service->requestImport(source.string()));h.process(0);
    REQUIRE(h.service->setRegion({3,32765}).status==state::AcceptStatus::Accepted);h.process(0);
    REQUIRE(h.service->setSliceCount(3+trial*3).status==state::AcceptStatus::Accepted);h.process(0);
    h.edit(0x100,12+12*(trial%3));h.edit(0x102,trial%7);h.edit(0x107,trial%3);h.edit(0x108,(trial/3)%3);h.edit(0x10f,trial%4);
    for(unsigned lane=0;lane<3;++lane){h.edit(*plugin::laneParameter(lane,plugin::LaneField::Enabled),1);
        h.edit(*plugin::laneParameter(lane,plugin::LaneField::Length),.2+.05*(trial%5));
        h.edit(*plugin::laneParameter(lane,plugin::LaneField::Transpose),double(int(trial%5)-2)*6);
        h.edit(*plugin::laneParameter(lane,plugin::LaneField::Direction),(trial+lane)%2);
        h.edit(*plugin::laneParameter(lane,plugin::LaneField::ReverseAmount),(trial%3)*.5);}
    REQUIRE(h.service->capturePattern().status==state::AcceptStatus::Accepted);h.process(0);REQUIRE(h.patch().captured.present);
    if(trial%3==0){h.process(1,0,true);REQUIRE(h.service->capturePattern().status==state::AcceptStatus::Accepted);
        REQUIRE(h.service->edit(0x100,-12).status==state::AcceptStatus::Accepted);REQUIRE(h.patch().replay.revision);}
}
void sameMusicalPatch(const state::PatchState& a,const state::PatchState& b){
    REQUIRE(a.hasSample && a.sample==b.sample && a.provenance==b.provenance && a.region==b.region && a.slices==b.slices && a.controls==b.controls && a.captured==b.captured);
    REQUIRE(a.working.engine==b.working.engine && a.working.initialRestart==b.working.initialRestart && a.working.bridge==b.working.bridge);
    REQUIRE(a.working.seedSequence==b.working.seedSequence && a.working.actionOrdinal==b.working.actionOrdinal && a.working.latestSeed==b.working.latestSeed);
    REQUIRE(a.replay==b.replay);
}
void checkCaptureBoundary(const fs::path& path,const state::PatchState& saved){
    // Pending trials save after frame zero. At 48 kHz the fifth 32 kHz
    // tick falls on frame six, whether we continue at one or seek to zero.
    for(unsigned start:{1u,0u}){
        Host host;host.loadFile(path);
        REQUIRE(saved.replay.revision && saved.working.bridge.hostSample==1);
        host.process(6-start,start,true);
        const auto before=std::make_unique<state::PatchState>(host.patch());
        REQUIRE(before->replay.revision==saved.replay.revision && before->captured==saved.captured);
        // An accepted folder relink can hold the visible working state at
        // its publication barrier. Capture resumes from the replay prefix.
        const auto& prefix=before->replay.working.bridge;
        REQUIRE(prefix.hostSample==6 && prefix.nativeTick==4);
        host.process(1,6,true);
        const auto after=std::make_unique<state::PatchState>(host.patch());
        REQUIRE(after->working.bridge.hostSample==7 && after->working.bridge.nativeTick==5);
        REQUIRE(after->captured.revision==saved.replay.revision && after->captured.controls==saved.replay.controls);
        REQUIRE(after->controls==saved.controls && !after->pendingIntentCount && !after->replay.revision);
    }
}
void saveAndReopen(Host& target,Host& reopened,const fs::path& evidence,unsigned trial){
    const auto path=evidence/("trial-"+std::to_string(trial)+"-state.bin");
    const auto saved=std::make_unique<state::PatchState>(target.patch());
    writeState(path,*saved);
    reopened.loadFile(path);
    sameMusicalPatch(reopened.patch(),*saved);
    if(trial%3==0)checkCaptureBoundary(path,*saved);
}
struct Render {std::vector<std::array<double,2>> audio;std::unique_ptr<state::PatchState> final;};
Render render(Host& h,unsigned partition){constexpr unsigned frames=96000;Render result;result.audio.resize(frames);
    const auto saved=std::make_unique<state::PatchState>(h.patch());
    const auto startingSample=saved->working.bridge.contextValid?saved->working.bridge.hostSample:0;
    const auto finalSample=startingSample+frames,finalTick=(finalSample-1)*32000/48000+1;h.prepare();
    test::BoundaryProbe probe;h.instance->setProbe(&probe);struct Clear{test::Vst3Harness& host;~Clear(){host.setProbe(nullptr);}} clear{*h.instance};test::resetGuards();
    // Resume the saved timeline. Sending frame zero again requests a seek.
    for(unsigned at=0;at<frames;){const unsigned count=std::min(partition,frames-at);h.process(count,startingSample+at,true);
        for(unsigned i=0;i<count;++i)for(unsigned channel=0;channel<2;++channel){const auto value=h.instance->sample64(channel,i);REQUIRE(std::isfinite(value));result.audio[at+i][channel]=value;}at+=count;}
    REQUIRE(test::guardCounts().clean());h.instance->setProbe(nullptr);result.final=std::make_unique<state::PatchState>(h.patch());
    const auto& clock=result.final->working.bridge;
    if(clock.hostSample!=finalSample || clock.nativeTick!=finalTick)
        std::cerr<<"Saved host sample "<<startingSample<<", expected final sample/tick "<<finalSample<<'/'<<finalTick
                 <<", observed "<<clock.hostSample<<'/'<<clock.nativeTick<<'\n';
    REQUIRE(clock.hostSample==finalSample && clock.nativeTick==finalTick);return result;
}
double compare(const Render& a,const Render& b){REQUIRE(a.audio.size()==b.audio.size());double error=0,energy=0;
    for(unsigned i=0;i<a.audio.size();++i)for(unsigned channel=0;channel<2;++channel){energy+=a.audio[i][channel]*a.audio[i][channel];error=std::max(error,std::abs(a.audio[i][channel]-b.audio[i][channel]));}
    REQUIRE(energy>0 && error<=1e-5);
    if(a.final->working.engine!=b.final->working.engine || a.final->captured!=b.final->captured || a.final->controls!=b.final->controls)
        std::cerr<<"FINAL_COMPARE error="<<error<<" engine="<<(a.final->working.engine==b.final->working.engine)<<" capture="<<(a.final->captured==b.final->captured)<<" controls="<<(a.final->controls==b.final->controls)
            <<" ticks="<<a.final->working.bridge.nativeTick<<','<<b.final->working.bridge.nativeTick<<" host_samples="<<a.final->working.bridge.hostSample<<','<<b.final->working.bridge.hostSample<<'\n';
    REQUIRE(a.final->working.engine==b.final->working.engine && a.final->captured==b.final->captured && a.final->controls==b.final->controls);
    REQUIRE(a.final->working.initialRestart==b.final->working.initialRestart && a.final->working.seedSequence==b.final->working.seedSequence &&
        a.final->working.actionOrdinal==b.final->working.actionOrdinal && a.final->working.latestSeed==b.final->working.latestSeed);return error;
}
std::string audioHash(const Render& render){return digest({reinterpret_cast<const std::byte*>(render.audio.data()),render.audio.size()*sizeof(render.audio[0])});}
}
int main(int argc,char** argv){if(argc!=3 || (std::string_view(argv[1])!="portable" && std::string_view(argv[1])!="collection")){std::cerr<<"usage: recovery_roundtrip_qualification portable|collection EVIDENCE_DIRECTORY\n";return 2;}
    const bool portable=std::string_view(argv[1])=="portable";const fs::path evidence=argv[2];fs::create_directories(evidence);std::ofstream summary(evidence/"summary.csv");REQUIRE(summary);
    summary<<"trial,storage,pending_capture,source_route,canonical_audio,source_file,reference_render,recovered_render,max_audio_error,frames,source_unavailable,old_root_unavailable,patch_equal,final_engine_equal,final_host_samples,final_native_ticks\n";
    int failures=0;
    for(unsigned trial=0;trial<10;++trial)failures+=test::run(std::string(portable?"portable":"collection")+" round trip "+std::to_string(trial),[&]{
        auto fixture=std::make_unique<test::portable::Rig>(trial%2);Host source;configure(source,fixture->original,trial);const auto original=fileHash(fixture->original);
        auto baseline=std::make_unique<state::PatchState>(source.patch());Host reference,target;fs::path output;std::string route="direct-payload";bool oldRootUnavailable=false;
        if(portable){
            reference.load(*baseline);REQUIRE(fileHash(fixture->original)==original);fs::remove(fixture->original);
            output=fixture->owned/"saved.marbls";source.ready(source.service->requestMedia(sample::MediaOperation::SavePortable,output.string()));
            REQUIRE(source.patch()==*baseline);const auto savedHash=fileHash(output);target.ready(target.service->requestMedia(sample::MediaOperation::LoadPortable,output.string()));
            sameMusicalPatch(target.patch(),*baseline);REQUIRE(target.patch().media.kind==state::ReferenceKind::PortablePayload && target.patch().media.location.view()==fs::canonical(output).string());
            REQUIRE(fileHash(output)==savedHash);
            // A fresh host reopening the normal state now reads the portable
            // payload directly; no manual audio callback or original-path wait.
            Host reopened;saveAndReopen(target,reopened,evidence,trial);
            auto expected=render(reference,64),actual=render(reopened,257);const auto error=compare(expected,actual);
            summary<<trial<<','<<(trial%2?"float32":"int32")<<','<<bool(baseline->replay.revision)<<','<<route<<','<<identity(baseline->sample.audio)<<','<<original<<','<<audioHash(expected)<<','<<audioHash(actual)<<','<<std::setprecision(17)<<error<<",96000,1,0,1,1,"<<actual.final->working.bridge.hostSample<<','<<actual.final->working.bridge.nativeTick<<'\n';
        }else {
            const auto root=fixture->owned/"project",moved=fixture->owned/"moved-project";fs::create_directory(root);
            if(trial%2){REQUIRE(fileHash(fixture->original)==original);fs::remove(fixture->original);route="typed-wav-fallback";}else route="verified-source-copy";
            const auto collected=source.ready(source.service->requestMedia(sample::MediaOperation::Collect,root.string()));output=std::string(collected.resultPath.view());REQUIRE(fs::is_regular_file(output));
            baseline=std::make_unique<state::PatchState>(source.patch());REQUIRE(baseline->media.kind==state::ReferenceKind::ProjectRelative);
            writeState(root/"plugin-state.bin",*baseline);const auto stateHash=fileHash(root/"plugin-state.bin"),collectedHash=fileHash(output);reference.loadFile(root/"plugin-state.bin");
            if(fs::exists(fixture->original)){REQUIRE(fileHash(fixture->original)==original);fs::remove(fixture->original);}fs::rename(root,moved);oldRootUnavailable=!fs::exists(root);REQUIRE(oldRootUnavailable);
            REQUIRE(fileHash(moved/"plugin-state.bin")==stateHash && fileHash(moved/std::string(baseline->media.location.view()))==collectedHash);
            target.loadFile(moved/"plugin-state.bin");REQUIRE(target.service->importStatus().availability==sample::MediaAvailability::Missing);
            target.ready(target.service->requestMedia(sample::MediaOperation::ProjectFolder,moved.string()));sameMusicalPatch(target.patch(),*baseline);
            REQUIRE(target.patch().media.kind==state::ReferenceKind::ProjectRelative && target.patch().media.rootHint.view()==fs::canonical(moved).string());
            Host reopened;saveAndReopen(target,reopened,evidence,trial);
            auto expected=render(reference,64),actual=render(reopened,257);const auto error=compare(expected,actual);
            summary<<trial<<','<<(trial%2?"float32":"int32")<<','<<bool(baseline->replay.revision)<<','<<route<<','<<identity(baseline->sample.audio)<<','<<original<<','<<audioHash(expected)<<','<<audioHash(actual)<<','<<std::setprecision(17)<<error<<",96000,1,"<<oldRootUnavailable<<",1,1,"<<actual.final->working.bridge.hostSample<<','<<actual.final->working.bridge.nativeTick<<'\n';
        }
        REQUIRE(!fs::exists(fixture->original));summary.flush();REQUIRE(summary);
    });
    return failures?1:0;
}
