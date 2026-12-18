// SPDX-License-Identifier: AGPL-3.0-only
#include "PatternFixture.h"
#include "plugin/Vst3Processor.h"
#include "PortableFixture.h"
#include <atomic>
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
std::unique_ptr<test::Vst3Harness> host(sample::ImportOptions options={}){
    IPtr<plugin::Vst3Processor> processor=owned(new plugin::Vst3Processor(options));return std::make_unique<test::Vst3Harness>(processor);
}
tresult load(test::Vst3Harness& host,const std::vector<std::uint8_t>& bytes){
    MemoryStream stream(const_cast<std::uint8_t*>(bytes.data()),bytes.size());auto before=std::chrono::steady_clock::now();
    const auto result=host.component().setState(&stream);REQUIRE(std::chrono::steady_clock::now()-before<std::chrono::seconds(30));return result;
}
void process(test::Vst3Harness& host,unsigned frames,bool playing=true,std::uint64_t position=0){auto context=test::context(position);if(!playing)context.state&=~ProcessContext::kPlaying;
    host.data().processContext=&context;REQUIRE(host.process(frames)==kResultOk);host.data().processContext=nullptr;}
unsigned firstSound(test::Vst3Harness& host,unsigned frames){for(unsigned i=0;i<frames;++i)if(host.sample64(0,i)!=0 || host.sample64(1,i)!=0)return i;return frames;}
struct Source {
    test::OwnedWave file;std::unique_ptr<test::Vst3Harness> instance=host();std::shared_ptr<plugin::PluginSession> service=test::session(instance->component());
    state::PatchState patch;std::vector<std::uint8_t> bytes;
    Source(){test::import(service,file.path);instance->prepare(48000,65536,kSample64);process(*instance,0,false);
        REQUIRE(service->edit(0x100,24).status==state::AcceptStatus::Accepted);REQUIRE(service->setRegion({100,90000}).status==state::AcceptStatus::Accepted);process(*instance,0,false);
        REQUIRE(service->capturePattern().status==state::AcceptStatus::Accepted);process(*instance,0,false);patch=test::saved(*instance);bytes=test::encoded(patch);}
};
struct Faults {
    std::atomic<std::uint64_t> now{1};std::atomic<unsigned> visits{0};std::atomic<bool> timeout{false},allocation{false};
    sample::ImportOptions options(){sample::ImportOptions o;o.hooks.context=this;
        o.hooks.nowNanoseconds=[](void* p) noexcept{return static_cast<Faults*>(p)->now.load();};
        o.hooks.checkpoint=[](void* p,sample::ImportStage stage,std::uint64_t,std::uint64_t) noexcept{auto& f=*static_cast<Faults*>(p);
            if(f.timeout && (stage==sample::ImportStage::Hash || stage==sample::ImportStage::Retirement)){++f.visits;f.now=30000000002ull;}};
        o.hooks.allowAllocation=[](void* p,sample::ImportAllocation kind,std::uint64_t) noexcept{auto& f=*static_cast<Faults*>(p);
            if(f.allocation && kind==sample::ImportAllocation::Pcm){++f.visits;return false;}return true;};return o;
    }
};
class FragmentStream final:public FObject,public IBStream {
    const std::vector<std::uint8_t>& bytes;std::size_t at=0;
public:
    unsigned maximumRequest=0;
    Faults* deadline=nullptr;
    explicit FragmentStream(const std::vector<std::uint8_t>& b):bytes(b){}
    tresult PLUGIN_API read(void* buffer,int32 requested,int32* actual) override{if(actual)*actual=0;if(!buffer || requested<0)return kInvalidArgument;
        if(deadline)deadline->now=30000000002ull;
        maximumRequest=std::max(maximumRequest,unsigned(requested));const auto count=std::min<std::size_t>({std::size_t(requested),std::size_t(3),bytes.size()-at});
        std::copy_n(bytes.data()+at,count,static_cast<std::uint8_t*>(buffer));at+=count;if(actual)*actual=count;return count?kResultOk:kResultFalse;}
    tresult PLUGIN_API write(void*,int32,int32*) override{return kNotImplemented;}
    tresult PLUGIN_API seek(int64,int32,int64*) override{return kNotImplemented;}
    tresult PLUGIN_API tell(int64* pos) override{if(!pos)return kInvalidArgument;*pos=at;return kResultOk;}
    DEFINE_INTERFACES DEF_INTERFACE(IBStream) END_DEFINE_INTERFACES(FObject)
    REFCOUNT_METHODS(FObject)
};
}
int main(){int failures=0;
    failures+=test::run("successful setState is ready before setActive and the first offline processing frame",[]{
        Source source;auto restored=host();auto service=test::session(restored->component());REQUIRE(load(*restored,source.bytes)==kResultOk);
        REQUIRE(test::saved(*restored)==source.patch && service->assetCount()==1);
        test::BoundaryProbe probe;
        struct ProbeReset{test::Vst3Harness& host;~ProbeReset(){host.setProbe(nullptr);}} reset{*restored};
        restored->setProbe(&probe);test::resetGuards();restored->prepare(48000,65536,kSample64,kOffline);
        process(*restored,32768);REQUIRE(test::guardCounts().clean());restored->setProbe(nullptr);
        process(*source.instance,32768);REQUIRE(test::energy(*restored,32768)>0 && firstSound(*restored,32768)==firstSound(*source.instance,32768));
    });
    failures+=test::run("repeated preparation preserves immediate captured saves and first playback",[]{
        Source source;
        auto target=host();
        auto service=test::session(target->component());
        REQUIRE(load(*target,source.bytes)==kResultOk);
        for(unsigned rate:{48000u,96000u,48000u}){
            target->prepare(rate,65536,kSample64);
            REQUIRE(service->assetCount()==1);
            REQUIRE(test::encoded(test::saved(*target))==source.bytes);
        }
        process(*source.instance,32768);
        process(*target,32768);
        REQUIRE(test::energy(*target,32768)>0);
        for(unsigned channel=0;channel<2;++channel)
            for(unsigned i=0;i<32768;++i)
                REQUIRE(target->sample64(channel,i)==source.instance->sample64(channel,i));
    });
    failures+=test::run("already-active restoration replaces the entire usable patch before output",[]{
        Source source;test::OwnedWave other(-4096,16384);auto target=host();auto service=test::session(target->component());test::import(service,other.path);target->prepare(48000,65536,kSample64);process(*target,1024);
        REQUIRE(load(*target,source.bytes)==kResultOk && test::saved(*target)==source.patch && service->assetCount()<=2);
        process(*target,0,false);process(*target,32768);process(*source.instance,32768);
        REQUIRE(test::energy(*target,32768)>0 && firstSound(*target,32768)==firstSound(*source.instance,32768));
        auto after=test::saved(*target);REQUIRE(after.sample==source.patch.sample && after.captured==source.patch.captured && after.controls==source.patch.controls);
    });
    failures+=test::run("stopped restoration and repeated immediate saves never require an audio handshake",[]{
        Source source;auto target=host();target->prepare(48000,128,kSample64);target->stop();REQUIRE(load(*target,source.bytes)==kResultOk);
        for(unsigned i=0;i<20;++i)REQUIRE(test::saved(*target)==source.patch);
    });
    failures+=test::run("missing media installs the saved silent recovery patch instead of unrelated prior audio",[]{
        Source source;REQUIRE(std::filesystem::remove(source.file.path));test::OwnedWave other;auto target=host();auto service=test::session(target->component());test::import(service,other.path);target->prepare(48000,65536,kSample64);process(*target,1024);
        REQUIRE(load(*target,source.bytes)==kResultOk && test::saved(*target)==source.patch);
        REQUIRE(target->processor().getTailSamples()==0);
        test::poison(*target,32768);process(*target,32768);
        REQUIRE(test::energy(*target,32768)==0 && test::saved(*target).captured==source.patch.captured);
        REQUIRE(service->importStatus().availability==sample::MediaAvailability::Missing);
    });
    failures+=test::run("changed bytes at the same reference install a silent Changed Sample patch",[]{
        Source source;{std::fstream out(source.file.path,std::ios::binary|std::ios::in|std::ios::out);REQUIRE(out);out.seekp(44);out.put(7);out.close();REQUIRE(out);}
        auto target=host();REQUIRE(load(*target,source.bytes)==kResultOk && test::saved(*target)==source.patch);target->prepare(48000,65536,kSample64);process(*target,32768);REQUIRE(test::energy(*target,32768)==0);
        REQUIRE(test::session(target->component())->importStatus().availability==sample::MediaAvailability::Changed);
    });
    failures+=test::run("null corrupt truncated oversized and unknown-version state retain the prior complete patch",[]{
        Source source;auto before=test::saved(*source.instance);REQUIRE(source.instance->component().setState(nullptr)!=kResultOk);
        std::vector<std::vector<std::uint8_t>> invalid;invalid.push_back({});invalid.push_back(source.bytes);invalid.back().resize(19);
        invalid.push_back(source.bytes);invalid.back().back()^=0x40;invalid.push_back(source.bytes);test::put32(invalid.back(),8,99);
        invalid.push_back(source.bytes);test::put32(invalid.back(),12,0xffffffff);invalid.push_back(source.bytes);invalid.back().push_back(0);
        for(const auto& bytes:invalid){REQUIRE(load(*source.instance,bytes)!=kResultOk);REQUIRE(test::saved(*source.instance)==before);}
        process(*source.instance,32768);REQUIRE(test::energy(*source.instance,32768)>0);
    });
    failures+=test::run("bounded short stream reads restore the same complete state",[]{
        Source source;auto target=host();IPtr<FragmentStream> stream=owned(new FragmentStream(source.bytes));REQUIRE(target->component().setState(stream)==kResultOk);
        REQUIRE(test::saved(*target)==source.patch && stream->maximumRequest<=65536);
    });
    failures+=test::run("readiness timeout retains the previous usable state within the deadline",[]{
        Source source;Faults faults;test::OwnedWave other;auto target=host(faults.options());auto service=test::session(target->component());test::import(service,other.path);target->prepare(48000,65536,kSample64);process(*target,0,false);auto before=test::saved(*target);
        faults.timeout=true;REQUIRE(load(*target,source.bytes)!=kResultOk && faults.visits>0);REQUIRE(test::saved(*target)==before && service->assetCount()==1);
        REQUIRE(target->processor().getTailSamples()==1200u*48000+8);
        faults.timeout=false;process(*target,32768);REQUIRE(test::energy(*target,32768)>0);
    });
    failures+=test::run("PCM reservation rejection retains all old controls media and captured values",[]{
        Source source;Faults faults;test::OwnedWave other;auto target=host(faults.options());auto service=test::session(target->component());test::import(service,other.path);target->prepare(48000,65536,kSample64);process(*target,0,false);
        REQUIRE(service->capturePattern().status==state::AcceptStatus::Accepted);process(*target,0,false);auto before=test::saved(*target);faults.allocation=true;
        REQUIRE(load(*target,source.bytes)!=kResultOk && faults.visits>0);REQUIRE(test::saved(*target)==before && service->assetCount()==1);
        faults.allocation=false;process(*target,32768);REQUIRE(test::energy(*target,32768)>0);
    });
    failures+=test::run("a restore cannot create a third decoded asset while callbacks are stopped",[]{
        Source source;Faults faults;test::OwnedWave old,second(-8192,4096);auto target=host(faults.options());auto service=test::session(target->component());test::import(service,old.path);target->prepare(48000,65536,kSample64);process(*target,0,false);
        test::import(service,second.path);REQUIRE(service->assetCount()==2);auto before=test::saved(*target);faults.timeout=true;
        REQUIRE(load(*target,source.bytes)!=kResultOk && faults.visits>0);REQUIRE(service->assetCount()==2 && test::saved(*target)==before);
    });
    failures+=test::run("restored pending Capture completes from its saved prefix before later edits while stopped",[]{
        Source source;process(*source.instance,1);auto capture=source.service->capturePattern();REQUIRE(capture.status==state::AcceptStatus::Accepted);
        REQUIRE(source.service->edit(0x100,-12).status==state::AcceptStatus::Accepted);auto pending=test::saved(*source.instance);REQUIRE(pending.replay.revision==capture.revision);
        auto target=host();REQUIRE(load(*target,test::encoded(pending))==kResultOk && test::saved(*target)==pending);target->prepare(48000,128,kSample64);process(*target,0,false);auto after=test::saved(*target);
        REQUIRE(after.captured.revision==capture.revision && after.captured.controls==pending.replay.controls && after.captured.restart==pending.replay.working.engine);
        REQUIRE(after.controls==pending.controls && after.pendingIntentCount==0 && !after.replay.revision);
    });
    failures+=test::run("restored reserved Reset retains later New Pattern and the captured baseline",[]{
        Source source;REQUIRE(source.service->resetToCapture().status==state::AcceptStatus::Accepted);REQUIRE(source.service->newPattern().status==state::AcceptStatus::Accepted);
        auto pending=test::saved(*source.instance);REQUIRE(pending.pendingResetRevision);auto target=host();REQUIRE(load(*target,test::encoded(pending))==kResultOk);
        target->prepare(48000,128,kSample64);process(*target,0,false);auto after=test::saved(*target);
        REQUIRE(after.working.engine==pending.working.engine && after.controls==pending.controls && after.captured==pending.captured && after.pendingIntentCount==0 && !after.pendingResetRevision);
    });
    failures+=test::run("an empty saved patch replaces prior playable media without decoding",[]{
        auto empty=host();auto patch=test::saved(*empty);Source source;
        REQUIRE(load(*source.instance,test::encoded(patch))==kResultOk && test::saved(*source.instance)==patch);
        process(*source.instance,32768);REQUIRE(test::energy(*source.instance,32768)==0);
        REQUIRE(source.service->importStatus().availability==sample::MediaAvailability::Empty);
    });
    failures+=test::run("changed canonical audio identity is a silent recovery patch even when source bytes match",[]{
        Source source;auto changed=source.patch;changed.sample.audio[0]^=1;changed.media.playable=changed.sample;changed.captured.sample=changed.sample;
        auto target=host();REQUIRE(load(*target,test::encoded(changed))==kResultOk && test::saved(*target)==changed);
        auto service=test::session(target->component());REQUIRE(service->assetCount()==0 && service->importStatus().availability==sample::MediaAvailability::Changed);
        target->prepare(48000,65536,kSample64);process(*target,32768);REQUIRE(test::energy(*target,32768)==0);
    });
    failures+=test::run("stream reads and engine validation are included in the readiness deadline",[]{
        Source source;Faults faults;auto target=host(faults.options());const auto before=test::saved(*target);
        IPtr<FragmentStream> stream=owned(new FragmentStream(source.bytes));stream->deadline=&faults;
        REQUIRE(target->component().setState(stream)!=kResultOk && test::saved(*target)==before);
        REQUIRE(test::session(target->component())->assetCount()==0);
    });
    failures+=test::run("missing restore reclaims an unconsumed Ready import after the audio switch",[]{
        Source source;REQUIRE(std::filesystem::remove(source.file.path));test::OwnedWave old,second(-8192,4096);
        auto target=host();auto service=test::session(target->component());test::import(service,old.path);target->prepare(48000,65536,kSample64);process(*target,0,false);
        test::import(service,second.path);REQUIRE(service->assetCount()==2);
        REQUIRE(load(*target,source.bytes)==kResultOk && test::saved(*target)==source.patch);process(*target,32768);REQUIRE(test::energy(*target,32768)==0);
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(5);
        while(service->assetCount() && std::chrono::steady_clock::now()<until)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        REQUIRE(service->assetCount()==0);REQUIRE(load(*target,source.bytes)==kResultOk);
    });
    failures+=test::run("saved engines can restore at a different supported host rate",[]{
        Source source;auto target=host();REQUIRE(load(*target,source.bytes)==kResultOk);
        target->prepare(96000,65536,kSample64);auto context=test::context(0,96000,true);target->data().processContext=&context;
        REQUIRE(target->process(65536)==kResultOk);target->data().processContext=nullptr;
        REQUIRE(test::energy(*target,65536)>0 && test::saved(*target).captured==source.patch.captured);
    });
    failures+=test::run("inconsistent saved bridge timing is rejected before committing the patch",[]{
        Source source;auto before=test::saved(*source.instance);auto invalid=source.patch;
        invalid.working.bridge.partialCount=1;
        REQUIRE(load(*source.instance,test::encoded(invalid))!=kResultOk && test::saved(*source.instance)==before);
        invalid=source.patch;invalid.working.bridge.latency+=1;
        REQUIRE(load(*source.instance,test::encoded(invalid))!=kResultOk && test::saved(*source.instance)==before);
    });
    failures+=test::run("host save and restore fit a default non-audio macOS worker stack",[]{
        Source source;auto target=host();std::atomic<bool> okay{false};
        std::jthread worker([&]{
            MemoryStream saved;if(source.instance->component().getState(&saved)!=kResultOk)return;
            MemoryStream input(saved.getData(),saved.getSize());if(target->component().setState(&input)!=kResultOk)return;
            MemoryStream restored;if(target->component().getState(&restored)!=kResultOk)return;
            okay=saved.getSize()==restored.getSize() && std::memcmp(saved.getData(),restored.getData(),saved.getSize())==0;
        });worker.join();REQUIRE(okay);REQUIRE(test::saved(*target)==source.patch);
    });
    failures+=test::run("portable payload reference is ready for immediate offline output without the original",[]{
        test::portable::Rig r;test::portable::fixture(r);state::PortableReader reader;REQUIRE(reader.open(r.destination.string())==state::PresetError::None);auto patch=*reader.patch();
        auto reference=host(),target=host();REQUIRE(load(*reference,test::encoded(r.before))==kResultOk);std::filesystem::remove(r.original);
        REQUIRE(load(*target,test::encoded(patch))==kResultOk && test::saved(*target)==patch);
        reference->prepare(48000,65536,kSample64,kOffline);target->prepare(48000,65536,kSample64,kOffline);
        process(*reference,32768);test::BoundaryProbe probe;struct Reset{test::Vst3Harness& h;~Reset(){h.setProbe(nullptr);}} reset{*target};target->setProbe(&probe);test::resetGuards();process(*target,32768);REQUIRE(test::guardCounts().clean());target->setProbe(nullptr);
        REQUIRE(test::energy(*target,32768)>0 && firstSound(*reference,32768)==firstSound(*target,32768));for(unsigned c=0;c<2;++c)for(unsigned n=0;n<32768;++n)REQUIRE(reference->sample64(c,n)==target->sample64(c,n));
    });
    for(bool changed:{false,true})failures+=test::run("missing or changed portable reference becomes the saved silent patch "+std::to_string(changed),[&]{
        test::portable::Rig r;test::portable::fixture(r);state::PortableReader reader;REQUIRE(reader.open(r.destination.string())==state::PresetError::None);auto patch=*reader.patch();
        if(changed){auto file=test::portable::read(r.destination);file.back()^=std::byte{1};test::portable::write(r.destination,file);}else std::filesystem::remove(r.destination);
        Source previous;REQUIRE(load(*previous.instance,test::encoded(patch))==kResultOk && test::saved(*previous.instance)==patch);process(*previous.instance,32768);REQUIRE(test::energy(*previous.instance,32768)==0);
        REQUIRE(previous.service->importStatus().availability==(changed?sample::MediaAvailability::Changed:sample::MediaAvailability::Missing));
    });
    failures+=test::run("incorrect saved portable payload range preserves the previous usable patch",[]{
        test::portable::Rig r;test::portable::fixture(r);state::PortableReader reader;REQUIRE(reader.open(r.destination.string())==state::PresetError::None);auto patch=*reader.patch();patch.media.payloadOffset+=4;
        Source previous;auto before=test::saved(*previous.instance);REQUIRE(load(*previous.instance,test::encoded(patch))!=kResultOk && test::saved(*previous.instance)==before);process(*previous.instance,32768);REQUIRE(test::energy(*previous.instance,32768)>0);
    });
    return failures?1:0;
}
