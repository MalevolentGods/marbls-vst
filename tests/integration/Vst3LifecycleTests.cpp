// SPDX-License-Identifier: AGPL-3.0-only
#include "PatternFixture.h"
#include "control/BeatScheduler.h"
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
struct Render {std::vector<std::array<double,2>> audio;std::unique_ptr<state::PatchState> patch;};
Render cycle(std::span<const std::uint8_t> bytes,unsigned rate,int size,unsigned partition){
    test::Vst3Harness host(*GetPluginFactory(),test::processorClass());MemoryStream stream(const_cast<std::uint8_t*>(bytes.data()),bytes.size());
    REQUIRE(host.component().setState(&stream)==kResultOk);host.prepare(rate,65536,size);
    test::BoundaryProbe probe;struct Clear{test::Vst3Harness& host;~Clear(){host.setProbe(nullptr);}} clear{host};host.setProbe(&probe);
    Render result;result.audio.resize(4096);
    for(unsigned at=0;at<4096;){const auto count=std::min(partition,4096-at);auto c=test::context(at,rate,true);
        c.state|=ProcessContext::kCycleActive|ProcessContext::kCycleValid;c.cycleStartMusic=0;c.cycleEndMusic=1024*2./rate;
        c.projectTimeMusic=(at%1024)*2./rate;host.data().processContext=&c;
        test::resetGuards();REQUIRE(host.process(count)==kResultOk && test::guardCounts().clean());
        for(unsigned i=0;i<count;++i)for(unsigned channel=0;channel<2;++channel)
            result.audio[at+i][channel]=size==kSample32?host.sample32(channel,i):host.sample64(channel,i);
        at+=count;
    }
    host.setProbe(nullptr);result.patch=std::make_unique<state::PatchState>(test::saved(host));return result;
}
}
int main(){std::cout<<std::unitbuf;int failures=0;
    failures+=test::run("adapter requests transport state and cycle metadata it consumes",[]{
        test::Vst3Harness host(*GetPluginFactory(),test::processorClass());IProcessContextRequirements* raw=nullptr;
        REQUIRE(host.processor().queryInterface(IProcessContextRequirements::iid,reinterpret_cast<void**>(&raw))==kResultOk);auto requirements=owned(raw);
        const auto expected=IProcessContextRequirements::kNeedTransportState|IProcessContextRequirements::kNeedCycleMusic|
            IProcessContextRequirements::kNeedTempo|IProcessContextRequirements::kNeedProjectTimeMusic;
        REQUIRE((requirements->getProcessContextRequirements()&expected)==expected);
    });
    for(unsigned rate:{44100u,48000u,88200u,96000u,176400u,192000u})for(bool captured:{false,true})
        failures+=test::run("within-block cycle equivalence rate "+std::to_string(rate)+" captured "+std::to_string(captured),[=]{
            test::PatternHost fixture(rate);fixture.edit(0x100,36);fixture.edit(0x32c,1);fixture.edit(0x32d,.125);
            fixture.process(257);fixture.process(0,false);
            if(captured){REQUIRE(fixture.service->capturePattern().status==state::AcceptStatus::Accepted);fixture.process(0,false);}
            auto initial=fixture.save();auto bytes=test::encoded(initial);
            const auto expected=cycle(bytes,rate,kSample64,4096);
            for(auto size:{kSample32,kSample64})for(unsigned partition:{1u,7u,64u,257u}){
                const auto actual=cycle(bytes,rate,size,partition);double energy=0;
                for(unsigned i=0;i<actual.audio.size();++i)for(unsigned c=0;c<2;++c){
                    REQUIRE(std::isfinite(actual.audio[i][c]));energy+=actual.audio[i][c]*actual.audio[i][c];
                    REQUIRE(std::abs(actual.audio[i][c]-expected.audio[i][c])<=1e-5);
                }
                REQUIRE(energy>0 && actual.patch->working.engine==expected.patch->working.engine);
                REQUIRE(actual.patch->controls==initial.controls && actual.patch->captured==initial.captured);
            }
        });
    for(bool fresh:{false,true})for(bool captured:{false,true})failures+=test::run("seek rebase retains controls and chosen restart semantics",[=]{
        test::PatternHost f;f.edit(0x100,36);f.process(511);f.process(0,false);
        if(captured){REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);f.process(0,false);}
        f.edit(0x201,fresh?1:0);f.edit(0x100,12);f.process(257);
        const auto before=f.save();f.position=123456;f.process(1);const auto after=f.save();
        const auto& engine=fresh?before.working.engine:captured?before.captured.restart:before.working.initialRestart;
        REQUIRE(after.working.engine==test::rebased(engine));REQUIRE(after.controls==before.controls && after.captured==before.captured);
        REQUIRE(after.working.bridge.hostSample==1 && after.working.bridge.nativeTick==1);
    });
    failures+=test::run("invalid Host context silences current voices immediately and valid context recovers",[]{
        test::PatternHost f;f.edit(0x32c,1);f.process(128);REQUIRE(test::energy(*f.host,128)>0);
        f.host->data().processContext=nullptr;REQUIRE(f.host->process(128)==kResultOk);REQUIRE(test::energy(*f.host,128)==0 && f.service->editorTelemetry().unsupportedContext);
        for(double bad:{0.,-1.,std::numeric_limits<double>::quiet_NaN()}){
            auto context=test::context(f.position);context.tempo=bad;f.host->data().processContext=&context;
            REQUIRE(f.host->process(128)==kResultOk && test::energy(*f.host,128)==0);
        }
        f.position=0;f.process(128);REQUIRE(test::energy(*f.host,128)>0 && !f.service->editorTelemetry().unsupportedContext);
    });
    for(bool prepareFirst:{false,true})failures+=test::run(prepareFirst?"tail on restore after setup":"tail on setup after restore",[&]{
        test::PatternHost source;
        auto ready=test::encoded(source.save());
        IPtr<IPluginFactory> factory=owned(GetPluginFactory());
        test::Vst3Harness host(*factory,test::processorClass());
        auto empty=test::encoded(test::saved(host));
        if(prepareFirst)host.prepare(48000,128,kSample32);
        MemoryStream loaded(ready.data(),ready.size());
        REQUIRE(host.component().setState(&loaded)==kResultOk);
        if(!prepareFirst)host.prepare(48000,128,kSample32);
        REQUIRE(host.processor().getTailSamples()==1200u*48000+8);
        REQUIRE(host.process(0)==kResultOk);
        REQUIRE(host.processor().getTailSamples()==1200u*48000+8);
        MemoryStream cleared(empty.data(),empty.size());
        REQUIRE(host.component().setState(&cleared)==kResultOk);
        REQUIRE(host.processor().getTailSamples()==0);
        REQUIRE(host.process(0)==kResultOk && host.processor().getTailSamples()==0);
    });
    failures+=test::run("all rates report fixed bridge latency and finite maximum sample tail",[]{
        test::PatternHost f;
        for(unsigned rate:{44100u,48000u,88200u,96000u,176400u,192000u}){
            f.host->prepare(rate,65536,kSample64);f.rate=rate;f.process(0,false);const auto delay=(5*rate+31999)/32000;
            REQUIRE(f.host->processor().getLatencySamples()==delay);REQUIRE(f.host->processor().getTailSamples()==1200u*rate+delay);
        }
        test::Vst3Harness empty(*GetPluginFactory(),test::processorClass());empty.prepare(48000,64,kSample32);REQUIRE(empty.processor().getTailSamples()==0);
    });
    return failures?1:0;
}
