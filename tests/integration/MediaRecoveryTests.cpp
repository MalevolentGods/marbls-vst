// SPDX-License-Identifier: AGPL-3.0-only
#include "PatternFixture.h"
#include "plugin/Vst3Processor.h"
#include <atomic>
#include <bit>
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
std::unique_ptr<test::Vst3Harness> makeHost(sample::ImportOptions options={}){
    IPtr<plugin::Vst3Processor> processor=owned(new plugin::Vst3Processor(options));return std::make_unique<test::Vst3Harness>(processor);
}
tresult load(test::Vst3Harness& host,const state::PatchState& patch){auto bytes=test::encoded(patch);MemoryStream stream(bytes.data(),bytes.size());return host.component().setState(&stream);}
void process(test::Vst3Harness& host,unsigned frames,bool playing=false){auto context=test::context(0,48000,playing);host.data().processContext=&context;
    const auto result=host.process(frames);host.data().processContext=nullptr;REQUIRE(result==kResultOk);}
sample::ImportTelemetry wait(std::shared_ptr<plugin::PluginSession> service,std::uint64_t request){
    REQUIRE(request);const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(10);
    for(;;){auto status=service->importStatus();REQUIRE(status.request==request);
        if(status.stage==sample::ImportStage::Ready || status.stage==sample::ImportStage::Failed || status.stage==sample::ImportStage::Cancelled || status.stage==sample::ImportStage::TimedOut)return status;
        REQUIRE(std::chrono::steady_clock::now()<until);std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
void sameMusicalPatch(const state::PatchState& a,const state::PatchState& b){
    REQUIRE(a.sample==b.sample && a.region==b.region && a.slices==b.slices && a.controls==b.controls && a.captured==b.captured);
    REQUIRE(a.working.engine==b.working.engine && a.working.initialRestart==b.working.initialRestart && a.working.bridge==b.working.bridge);
    REQUIRE(a.working.seedSequence==b.working.seedSequence && a.working.latestSeed==b.working.latestSeed && a.working.actionOrdinal==b.working.actionOrdinal);
    REQUIRE(a.factoryScales==b.factoryScales && a.provenance==b.provenance);
}
struct Source {
    test::OwnedWave file;std::unique_ptr<test::Vst3Harness> host=makeHost();std::shared_ptr<plugin::PluginSession> service=test::session(host->component());state::PatchState patch;
    Source(){test::import(service,file.path);host->prepare(48000,65536,kSample64);process(*host,0);
        REQUIRE(service->setRegion({100,90000}).status==state::AcceptStatus::Accepted);REQUIRE(service->setSliceCount(7).status==state::AcceptStatus::Accepted);process(*host,0);
        REQUIRE(service->edit(0x100,24).status==state::AcceptStatus::Accepted);process(*host,0);REQUIRE(service->capturePattern().status==state::AcceptStatus::Accepted);process(*host,0);patch=test::saved(*host);}
};
// Same exact .25/-.125 playable values in a different typed representation.
void floatRepresentation(const std::string& path){
    std::ofstream out(path,std::ios::binary|std::ios::trunc);auto number=[&](std::uint32_t v,unsigned n){for(unsigned i=0;i<n;++i)out.put(char(v>>(i*8)));};
    constexpr unsigned frames=96000,bytes=frames*8;
    out.write("RIFF",4);number(36+bytes,4);out.write("WAVEfmt ",8);number(16,4);number(3,2);number(2,2);number(48000,4);number(384000,4);number(8,2);number(32,2);out.write("data",4);number(bytes,4);
    for(unsigned i=0;i<frames;++i){number(std::bit_cast<std::uint32_t>(.25f),4);number(std::bit_cast<std::uint32_t>(-.125f),4);}out.close();REQUIRE(out);
}
struct CancelAtHash {
    std::weak_ptr<plugin::PluginSession> service;std::atomic<bool> armed{false};std::atomic<unsigned> visits{0};
    sample::ImportOptions options(){sample::ImportOptions o;o.hooks.context=this;
        o.hooks.checkpoint=[](void* p,sample::ImportStage stage,std::uint64_t request,std::uint64_t) noexcept{
            auto& self=*static_cast<CancelAtHash*>(p);if(stage==sample::ImportStage::Hash && self.armed.exchange(false)){
                ++self.visits;if(auto service=self.service.lock())service->cancelImport(request);
            }
        };return o;
    }
};
}
int main(){int failures=0;
    failures+=test::run("unchanged external references restore the complete saved patch without copying source",[]{
        Source source;const auto bytes=std::filesystem::file_size(source.file.path);REQUIRE(source.patch.media.referencedBytes==bytes);auto target=makeHost();REQUIRE(load(*target,source.patch)==kResultOk);
        REQUIRE(test::saved(*target)==source.patch && std::filesystem::file_size(source.file.path)==bytes);
        target->prepare(48000,65536,kSample64);process(*target,32768,true);REQUIRE(test::energy(*target,32768)>0);
    });
    failures+=test::run("already loaded audio survives source disappearance with the original reference intact",[]{
        Source source;REQUIRE(std::filesystem::remove(source.file.path));process(*source.host,32768,true);
        REQUIRE(test::energy(*source.host,32768)>0);auto after=test::saved(*source.host);
        REQUIRE(after.media==source.patch.media && after.sample==source.patch.sample && after.provenance==source.patch.provenance && after.captured==source.patch.captured);
    });
    failures+=test::run("explicit exact-content relink recovers missing media and preserves the complete musical patch",[]{
        Source source;test::OwnedWave relocated;REQUIRE(std::filesystem::remove(source.file.path));auto target=makeHost();auto service=test::session(target->component());REQUIRE(load(*target,source.patch)==kResultOk);
        target->prepare(48000,65536,kSample64);process(*target,0);auto before=test::saved(*target);
        REQUIRE(target->processor().getTailSamples()==0);
        auto status=wait(service,service->requestRelink(relocated.path));REQUIRE(status.stage==sample::ImportStage::Ready);
        REQUIRE(target->processor().getTailSamples()==1200u*48000+8);
        auto immediate=test::saved(*target);sameMusicalPatch(immediate,before);REQUIRE(immediate.media.location.view()==relocated.path && immediate.media.referencedFile==before.media.referencedFile);
        process(*target,0);sameMusicalPatch(test::saved(*target),before);process(*target,32768,true);REQUIRE(test::energy(*target,32768)>0);
    });
    failures+=test::run("changed bytes with identical audio require explicit relink across typed representations",[]{
        Source source;floatRepresentation(source.file.path);auto target=makeHost();auto service=test::session(target->component());REQUIRE(load(*target,source.patch)==kResultOk);
        REQUIRE(service->importStatus().availability==sample::MediaAvailability::Changed);
        target->prepare(48000,65536,kSample64);process(*target,0);auto before=test::saved(*target);
        auto status=wait(service,service->requestRelink(source.file.path));REQUIRE(status.stage==sample::ImportStage::Ready);
        auto after=test::saved(*target);sameMusicalPatch(after,before);REQUIRE(after.media.storage==state::Storage::Float32Pcm);
        REQUIRE(after.media.referencedFile!=before.media.referencedFile && after.provenance.originalFile==before.provenance.originalFile);
        REQUIRE(after.provenance.decoder==before.provenance.decoder);process(*target,32768,true);REQUIRE(test::energy(*target,32768)>0);
    });
    failures+=test::run("wrong-content relink never substitutes audio or resets captured edits",[]{
        Source source;test::OwnedWave wrong(-8192,4096);const auto before=test::saved(*source.host);
        auto status=wait(source.service,source.service->requestRelink(wrong.path));REQUIRE(status.stage==sample::ImportStage::Failed);
        REQUIRE(test::saved(*source.host)==before && source.service->assetCount()==1);process(*source.host,32768,true);REQUIRE(test::energy(*source.host,32768)>0);
    });
    failures+=test::run("failed intentional replacement preserves state and successful replacement resets source edits",[]{
        Source source;const auto before=test::saved(*source.host);auto failed=wait(source.service,source.service->requestImport(source.file.path+"-missing"));
        REQUIRE(failed.stage==sample::ImportStage::Failed && test::saved(*source.host)==before);
        test::OwnedWave other(-8192,4096,48000);test::import(source.service,other.path);auto after=test::saved(*source.host);
        REQUIRE(after.sample!=before.sample && !after.captured.present && after.region.start==0 && after.region.end==48000 && after.slices.requested==16);
        REQUIRE(after.provenance.originalFile!=before.provenance.originalFile);process(*source.host,0);
    });
    failures+=test::run("cancelled relink retains the entire prior usable patch",[]{
        CancelAtHash cancel;test::OwnedWave file,matching;auto target=makeHost(cancel.options());auto service=test::session(target->component());cancel.service=service;
        test::import(service,file.path);target->prepare(48000,65536,kSample64);process(*target,0);auto before=test::saved(*target);cancel.armed=true;
        auto status=wait(service,service->requestRelink(matching.path));REQUIRE(status.stage==sample::ImportStage::Cancelled && cancel.visits==1);
        REQUIRE(test::saved(*target)==before);process(*target,32768,true);REQUIRE(test::energy(*target,32768)>0);
    });
    failures+=test::run("relink preserves a pending Capture prefix and later accepted controls",[]{
        Source source;test::OwnedWave matching;process(*source.host,1,true);auto capture=source.service->capturePattern();REQUIRE(capture.status==state::AcceptStatus::Accepted);
        REQUIRE(source.service->edit(0x100,-12).status==state::AcceptStatus::Accepted);auto before=test::saved(*source.host);REQUIRE(before.replay.revision==capture.revision);
        auto status=wait(source.service,source.service->requestRelink(matching.path));REQUIRE(status.stage==sample::ImportStage::Ready);
        auto after=test::saved(*source.host);REQUIRE(after.replay==before.replay && after.captured==before.captured && after.controls==before.controls && after.media.location.view()==matching.path);
        process(*source.host,0);after=test::saved(*source.host);REQUIRE(after.captured.revision==capture.revision && after.captured.controls==before.replay.controls && after.controls==before.controls);
    });
    failures+=test::run("current-envelope reference-byte metadata round trips with known or unspecified length",[]{
        Source source;auto unspecified=source.patch;unspecified.media.referencedBytes=0;auto baseBytes=test::encoded(unspecified);state::PatchState decoded;
        REQUIRE(state::decodeState(baseBytes,decoded)==state::StateError::None && decoded==unspecified);
        auto current=unspecified;current.media.referencedBytes=std::filesystem::file_size(source.file.path);auto bytes=test::encoded(current);
        REQUIRE(state::decodeState(bytes,decoded)==state::StateError::None && decoded==current && bytes.size()==baseBytes.size()+12);
        auto bad=bytes;bad[bad.size()-12]^=1;test::put32(bad,16,state::stateChecksum(std::span(bad).subspan(20)));
        REQUIRE(state::decodeState(bad,decoded)==state::StateError::TrailingBytes && decoded==current);
        auto oversized=current;oversized.media.referencedBytes=2147483649ull;std::vector<std::uint8_t> scratch(state::maxPayloadBytes+20);
        REQUIRE(state::encodeState(oversized,scratch).error!=state::StateError::None);
    });
    failures+=test::run("matching relink preserves active voice envelopes and exact subsequent audio",[]{
        Source source;test::OwnedWave matching;floatRepresentation(matching.path);auto reference=makeHost();auto target=makeHost();
        REQUIRE(load(*reference,source.patch)==kResultOk && load(*target,source.patch)==kResultOk);
        reference->prepare(48000,65536,kSample64);target->prepare(48000,65536,kSample64);
        process(*reference,5000,true);process(*target,5000,true);REQUIRE(test::energy(*target,5000)>0);
        auto service=test::session(target->component());REQUIRE(wait(service,service->requestRelink(matching.path)).stage==sample::ImportStage::Ready);
        process(*reference,4096,true);test::BoundaryProbe probe;
        struct ProbeReset{test::Vst3Harness& host;~ProbeReset(){host.setProbe(nullptr);}} reset{*target};
        target->setProbe(&probe);test::resetGuards();process(*target,4096,true);REQUIRE(test::guardCounts().clean());target->setProbe(nullptr);
        for(unsigned c=0;c<2;++c)for(unsigned i=0;i<4096;++i)REQUIRE(reference->sample64(c,i)==target->sample64(c,i));
        REQUIRE(test::saved(*target).captured==source.patch.captured);
    });
    failures+=test::run("immediate save and host restore retain a relink behind pending Capture and edits",[]{
        Source source;test::OwnedWave matching;process(*source.host,1,true);auto capture=source.service->capturePattern();REQUIRE(capture.status==state::AcceptStatus::Accepted);
        REQUIRE(source.service->edit(0x100,-12).status==state::AcceptStatus::Accepted);auto prefix=test::saved(*source.host).replay;
        REQUIRE(wait(source.service,source.service->requestRelink(matching.path)).stage==sample::ImportStage::Ready);
        auto pending=test::saved(*source.host);REQUIRE(pending.pendingIntentCount==3 && pending.pendingIntents[2].folded);
        auto target=makeHost();REQUIRE(load(*target,pending)==kResultOk && test::saved(*target)==pending);
        target->prepare(48000,65536,kSample64);process(*target,0);auto after=test::saved(*target);
        REQUIRE(after.media==pending.media && after.captured.revision==capture.revision && after.captured.controls==prefix.controls && after.controls==pending.controls);
        REQUIRE(after.pendingIntentCount==0 && !after.replay.revision);
    });
    failures+=test::run("reserved Reset preserves an accepted relink and still performs its asset handoff",[]{
        Source source;test::OwnedWave matching;REQUIRE(wait(source.service,source.service->requestRelink(matching.path)).stage==sample::ImportStage::Ready);
        REQUIRE(source.service->resetToCapture().status==state::AcceptStatus::Accepted);process(*source.host,0);
        auto after=test::saved(*source.host);REQUIRE(after.media.location.view()==matching.path && after.captured==source.patch.captured && !after.pendingIntentCount);
        process(*source.host,32768,true);REQUIRE(test::energy(*source.host,32768)>0);
    });
    return failures?1:0;
}
