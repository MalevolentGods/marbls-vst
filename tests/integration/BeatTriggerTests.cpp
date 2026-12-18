// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginFixture.h"
#include "StateFixture.h"
#include "control/BeatScheduler.h"
#include "plugin/Vst3Processor.h"
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
struct Rig {
    test::Vst3Harness host{*GetPluginFactory(),test::processorClass()};
    std::shared_ptr<plugin::PluginSession> service=test::session(host.component());
    test::BoundaryProbe probe;
    ProcessContext context=test::context(0,48000,false);
    explicit Rig(std::string_view file){
        auto initial=std::make_unique<state::PatchState>(test::saved(host));control::MarblesEngine engine;engine.init(123);
        initial->working.engine=initial->working.initialRestart=test::coreArchive(engine);
        initial->working.latestSeed=123;initial->working.beat={};initial->working.beat.random=initial->working.initialBeat=control::BeatScheduler::seeds(123);
        auto bytes=test::encoded(*initial);MemoryStream stream(bytes.data(),bytes.size());REQUIRE(host.component().setState(&stream)==kResultOk);
        host.prepare(48000,65536,kSample64);process(0,0,false);test::import(service,file);process(0,0,false);
    }
    ~Rig(){host.setProbe(nullptr);}
    void process(unsigned frames,double ppq,bool playing=true){context.projectTimeMusic=ppq;
        if(playing)context.state|=ProcessContext::kPlaying;else context.state&=~ProcessContext::kPlaying;
        host.data().processContext=&context;REQUIRE(host.process(frames)==kResultOk);host.data().processContext=nullptr;
    }
    void edit(ParamID id,double value){REQUIRE(service->edit(id,value).status==state::AcceptStatus::Accepted);process(0,0,false);}
};
struct Render {std::vector<double> audio;state::PatchState patch;};
Render render(std::string_view file,unsigned partition){Rig r(file);r.edit(0x32c,2);r.edit(0x30c,1);r.edit(0x30d,.25);r.edit(0x300,1);
    Render out;out.audio.reserve(192000);test::resetGuards();r.host.setProbe(&r.probe);
    for(unsigned at=0;at<192000;){auto frames=std::min(partition,192000-at);r.process(frames,at*2./48000);
        for(unsigned i=0;i<frames;++i)out.audio.push_back(r.host.sample64(0,i));at+=frames;}
    r.host.setProbe(nullptr);REQUIRE(test::guardCounts().clean());out.patch=test::saved(r.host);return out;
}
}
int main(){int failures=0;test::OwnedWave wave;
    failures+=test::run("Live tempo automation preserves every delayed grid hit and resets only at wraps",[&]{
        struct Span {unsigned frame;int sample;double ppq,bpm;};
        constexpr Span spans[]{
#include "../fixtures/LiveTempo.inc"
        };
        constexpr unsigned loop=124832;
        Rig source(wave.path);source.edit(0x32c,1);source.edit(0x32d,.125);
        auto bytes=test::encoded(test::saved(source.host));
        for(auto mode:{kRealtime,kOffline}){
            struct Trace {std::array<std::uint64_t,120> frames{};unsigned count{};} trace;
            auto processor=owned(new plugin::Vst3Processor);
            test::Vst3Harness host(static_cast<IComponent*>(processor.get()));
            MemoryStream stream(bytes.data(),bytes.size());
            REQUIRE(host.component().setState(&stream)==kResultOk);
            REQUIRE(processor->setEventObserver({&trace,[](void* p,const plugin::EventObservation& event) noexcept{
                auto& t=*static_cast<Trace*>(p);
                if(t.count<t.frames.size())t.frames[t.count]=event.renderedFrame;
                ++t.count;
            }}));
            host.prepare(48000,128,kSample32,mode);
            test::BoundaryProbe probe;
            struct Clear {test::Vst3Harness& host;~Clear(){host.setProbe(nullptr);}} clear{host};
            host.setProbe(&probe);
            std::vector<unsigned> expected;
            unsigned span=0;
            bool continuous=true;
            for(unsigned at=0;at<3*loop;){
                if(span+1<std::size(spans) && spans[span+1].frame==at)++span;
                const auto& s=spans[span];
                const auto count=std::min(128-at%128,loop-at%loop);
                auto c=test::context(s.sample+(at-s.frame));
                c.state|=ProcessContext::kCycleActive|ProcessContext::kCycleValid;
                c.cycleEndMusic=5;c.tempo=s.bpm;
                const double step=s.bpm/(60*48000);
                c.projectTimeMusic=s.ppq+(at-s.frame)*step;
                // Independent grid oracle. Crossings survive tempo changes with the same latency.
                for(unsigned j=0;j<count;++j)
                    if(expected.size()<40*(1+at/loop) && c.projectTimeMusic+j*step+1.e-10>=(expected.size()%40)*.125)
                        expected.push_back(at+j+8);
                host.data().processContext=&c;
                test::resetGuards();REQUIRE(host.process(count)==kResultOk && test::guardCounts().clean());
                at+=count;
                if(span+1<std::size(spans) && spans[span+1].frame==at)
                    continuous&=test::saved(host).working.bridge.hostSample==1+(at-1)%loop;
            }
            host.setProbe(nullptr);
            std::cout<<"Live ramp mode "<<mode<<" starts "<<trace.count<<" of "<<expected.size()<<"\n";
            REQUIRE(expected.size()==120 && trace.count==120);
            REQUIRE(std::equal(expected.begin(),expected.end(),trace.frames.begin()));
            REQUIRE(trace.frames[8]==188165-161536 && trace.frames[98]==477829-161536);
            REQUIRE(continuous && test::saved(host).working.bridge.hostSample==loop);
        }
    });
    failures+=test::run("tempo correction on a linear clock survives empty notification and preserves sounding voices",[&]{
        Rig r(wave.path);r.edit(0x32c,1);r.edit(0x325,-24);
        r.process(128,0);
        REQUIRE(r.service->editorTelemetry().playheadCount==1);
        r.context.tempo=150;r.context.projectTimeSamples=128;
        // Half the previous block at 120 BPM, half at 150.
        const double ppq=144*2./48000;
        r.process(0,ppq);r.process(256,ppq);
        REQUIRE(test::saved(r.host).working.bridge.hostSample==384);
        REQUIRE(r.service->editorTelemetry().playheadCount==1);
    });
    failures+=test::run("small seeks and a simultaneous tempo change and seek discard pending hits",[&]{
        for(auto delta:{-1,1,64}){
            Rig r(wave.path);r.edit(0x32c,1);r.process(4,0);
            if(delta==64)r.context.tempo=150;
            r.context.projectTimeSamples=4+delta;
            r.process(32,(4+delta)*2./48000);
            REQUIRE(test::saved(r.host).working.bridge.hostSample==32);
            REQUIRE(r.service->editorTelemetry().playheadCount==0);
        }
        // This PPQ delta fits the two tempos but the sample counter jumped
        // one frame and does not match a tempo-scaled project position.
        Rig r(wave.path);r.edit(0x32c,1);r.process(4,0);
        r.context.tempo=150;r.context.projectTimeSamples=5;
        r.process(32,5*2./48000);
        REQUIRE(test::saved(r.host).working.bridge.hostSample==32);
        REQUIRE(r.service->editorTelemetry().playheadCount==0);
    });
    failures+=test::run("fixed beat starts on the next grid with reported latency and no rhythm duplicates",[&]{
        Rig r(wave.path);r.edit(0x32c,1);const unsigned until=16800+r.host.processor().getLatencySamples();
        r.process(until,.3);REQUIRE(test::energy(r.host,until)==0 && r.service->editorTelemetry().playheadCount==0);
        r.process(2,.3+until*2./48000);REQUIRE(r.service->editorTelemetry().playheadCount==1 && test::energy(r.host,2)>0);
        r.process(6000,1+(r.host.processor().getLatencySamples()+2)*2./48000);REQUIRE(r.service->editorTelemetry().playheadCount==0);
    });
    failures+=test::run("mixed Beat Random audio and core state agree across block partitions",[&]{
        const auto a=render(wave.path,64),b=render(wave.path,257);REQUIRE(a.audio.size()==b.audio.size());double error=0;
        for(unsigned i=0;i<a.audio.size();++i)error=std::max(error,std::abs(a.audio[i]-b.audio[i]));REQUIRE(error<1e-5);
        REQUIRE(a.patch.working.engine==b.patch.working.engine && a.patch.working.beat.random==b.patch.working.beat.random);
        REQUIRE(a.patch.working.beat.lanes==b.patch.working.beat.lanes && a.patch.working.beat.pending==b.patch.working.beat.pending);
    });
    failures+=test::run("capacity and muting do not perturb random scheduling or Marbles",[&]{
        Rig a(wave.path),b(wave.path);a.edit(0x32c,2);b.edit(0x32c,2);a.edit(0x32b,1);b.edit(0x320,0);
        REQUIRE(a.service->setSliceCount(1).status==state::AcceptStatus::Accepted);REQUIRE(b.service->setSliceCount(1).status==state::AcceptStatus::Accepted);a.process(0,0,false);b.process(0,0,false);
        for(unsigned at=0;at<96000;at+=1000){a.process(1000,at*2./48000);b.process(1000,at*2./48000);}
        REQUIRE(a.service->editorTelemetry().overloads>0);
        auto x=test::saved(a.host),y=test::saved(b.host);REQUIRE(x.working.engine==y.working.engine && x.working.beat==y.working.beat);
    });
    failures+=test::run("capture reset new pattern and restart preserve independent random baselines",[&]{
        Rig r(wave.path);r.edit(0x32c,2);r.process(48000,0);r.process(0,2,false);
        const auto before=test::saved(r.host);REQUIRE(r.service->capturePattern().status==state::AcceptStatus::Accepted);r.process(0,2,false);
        auto captured=test::saved(r.host);REQUIRE(captured.captured.beatRestart==before.working.beat.random);
        REQUIRE(r.service->newPattern().status==state::AcceptStatus::Accepted);r.process(0,2,false);
        REQUIRE(test::saved(r.host).working.beat.random!=captured.captured.beatRestart);
        REQUIRE(r.service->resetToCapture().status==state::AcceptStatus::Accepted);r.process(0,2,false);
        REQUIRE(test::saved(r.host).working.beat.random==captured.captured.beatRestart);
        r.process(48000,0);const auto first=test::saved(r.host).working.beat.random;r.process(0,2,false);r.process(48000,0);
        REQUIRE(test::saved(r.host).working.beat.random==first);
        r.process(0,2,false);r.edit(0x201,1);const auto prior=test::saved(r.host).working.beat.random;r.process(32,0);
        REQUIRE(test::saved(r.host).working.beat.random!=prior);
    });
    failures+=test::run("restoring at the next host position resumes exact scheduler continuation",[&]{
        Rig original(wave.path),restored(wave.path);original.edit(0x32c,2);original.process(3217,0);
        const auto source=test::saved(original.host);auto bytes=test::encoded(source);MemoryStream stream(bytes.data(),bytes.size());
        REQUIRE(restored.host.component().setState(&stream)==kResultOk);
        original.process(48000,3217*2./48000);restored.process(48000,3217*2./48000);
        const auto a=test::saved(original.host),b=test::saved(restored.host);
        REQUIRE(a.working.beat==b.working.beat && a.working.engine==b.working.engine);
        // Relocating the transport reanchors instead of replaying the saved backlog.
        restored.process(256,16.3);REQUIRE(restored.service->editorTelemetry().playheadCount==0);
    });
    failures+=test::run("seek loop Panic and MIDI source flush scheduled beat events",[&]{
        Rig r(wave.path);r.edit(0x32c,1);r.edit(0x32d,.125);r.process(4,0);REQUIRE(r.service->editorTelemetry().playheadCount==0);
        r.process(32,.3);REQUIRE(r.service->editorTelemetry().playheadCount==0);
        r.process(0,.3,false);r.context.cycleStartMusic=0;r.context.cycleEndMusic=.125;
        r.context.state|=ProcessContext::kCycleActive|ProcessContext::kCycleValid;r.process(6016,0);
        REQUIRE(r.service->editorTelemetry().playheadCount>0);
        r.service->panic();r.process(6000,.01);REQUIRE(r.service->editorTelemetry().playheadCount==0);
        r.process(0,0,false);r.edit(0x200,1);r.process(6000,0);REQUIRE(r.service->editorTelemetry().playheadCount==0);
    });
    return failures?1:0;
}
