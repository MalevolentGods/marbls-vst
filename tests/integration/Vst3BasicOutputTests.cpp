// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginFixture.h"
#include "plugin/Vst3Controller.h"
#include "pluginterfaces/vst/vstspeaker.h"
#include <climits>
#include <atomic>
#include <barrier>
#include "public.sdk/source/vst/hosting/eventlist.h"
#include <cmath>
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
int main(){int failures=0;auto* factory=GetPluginFactory();
    failures+=test::run("fixed factory classes and SDK bus scaffolding",[&]{
        REQUIRE(factory && factory->countClasses()==2);PClassInfo info{};REQUIRE(factory->getClassInfo(0,&info)==kResultOk);
        REQUIRE(FUnknownPrivate::iidEqual(info.cid,test::processorClass()));
        test::Vst3Harness host(*factory,test::processorClass());TUID controller{};REQUIRE(host.component().getControllerClassId(controller)==kResultOk);
        REQUIRE(FUnknownPrivate::iidEqual(controller,FUID(plugin::controllerUid[0],plugin::controllerUid[1],plugin::controllerUid[2],plugin::controllerUid[3])));
        REQUIRE(host.component().getBusCount(kAudio,kInput)==0 && host.component().getBusCount(kAudio,kOutput)==1);
        REQUIRE(host.component().getBusCount(kEvent,kInput)==1 && host.component().getBusCount(kEvent,kOutput)==0);
        IPluginFactory2* second=nullptr;REQUIRE(factory->queryInterface(IPluginFactory2::iid,reinterpret_cast<void**>(&second))==kResultOk);auto keep=owned(second);PClassInfo2 details{};
        REQUIRE(keep->getClassInfo2(0,&details)==kResultOk && !(details.classFlags&kDistributable));
    });
    failures+=test::run("controller parameters and explicit per-instance connection",[&]{
        test::Vst3Harness host(*factory,test::processorClass());auto source=test::session(host.component());TUID uid{};REQUIRE(host.component().getControllerClassId(uid)==kResultOk);
        IEditController* raw=nullptr;REQUIRE(factory->createInstance(uid,IEditController::iid,reinterpret_cast<void**>(&raw))==kResultOk);auto controller=owned(raw);HostApplication app;
        REQUIRE(controller->initialize(&app)==kResultOk);REQUIRE(controller->getParameterCount()==64);
        for(int i=0;i<64;++i){ParameterInfo info{};REQUIRE(controller->getParameterInfo(i,info)==kResultOk);REQUIRE(info.id==plugin::parameters()[i].id);}
        IConnectionPoint *a=nullptr,*b=nullptr;REQUIRE(host.component().queryInterface(IConnectionPoint::iid,reinterpret_cast<void**>(&a))==kResultOk);
        REQUIRE(controller->queryInterface(IConnectionPoint::iid,reinterpret_cast<void**>(&b))==kResultOk);auto first=owned(a),second=owned(b);
        REQUIRE(first->connect(second)==kResultOk && second->connect(first)==kResultOk);REQUIRE(test::session(*controller)==source);
        REQUIRE(second->disconnect(first)==kResultOk && first->disconnect(second)==kResultOk);REQUIRE(controller->terminate()==kResultOk);
    });
    failures+=test::run("alternate bus arrangements and invalid processing configurations reject",[&]{
        test::Vst3Harness host(*factory,test::processorClass());SpeakerArrangement mono=SpeakerArr::kMono,stereo=SpeakerArr::kStereo;
        REQUIRE(host.processor().setBusArrangements(nullptr,0,&mono,1)!=kResultOk);
        REQUIRE(host.processor().setBusArrangements(&stereo,1,&stereo,1)!=kResultOk);
        REQUIRE(host.processor().canProcessSampleSize(9)==kResultFalse);
        for(double rate:{0.,12345.,std::numeric_limits<double>::quiet_NaN()}){ProcessSetup setup{kRealtime,kSample32,128,rate};REQUIRE(host.processor().setupProcessing(setup)!=kResultOk);}
        for(int frames:{0,-1,65537}){ProcessSetup setup{kRealtime,kSample32,frames,48000};REQUIRE(host.processor().setupProcessing(setup)!=kResultOk);}
    });
    failures+=test::run("initial empty state serializes a bounded reference-only patch",[&]{
        test::Vst3Harness host(*factory,test::processorClass());auto patch=test::saved(host);REQUIRE(!patch.hasSample && patch.media.kind==state::ReferenceKind::None);
    });
    for(int size:{kSample32,kSample64})failures+=test::run("actual SDK sample size "+std::to_string(size)+" zero variable large frames latency and guards",[&]{
        test::BoundaryProbe probe;test::Vst3Harness host(*factory,test::processorClass());host.setProbe(&probe);
        for(unsigned rate:{44100,48000,88200,96000,176400,192000}){
            test::resetGuards();host.prepare(rate,65536,size);REQUIRE(host.processor().getLatencySamples()==(5*rate+31999)/32000);
            for(int count:{0,1,7,64,128,257,512,4096,65536}){test::poison(host,count);REQUIRE(host.process(count)==kResultOk);REQUIRE(test::energy(host,count)==0);}
            host.stop();REQUIRE(test::guardCounts().clean());
        }host.setProbe(nullptr);
    });
    for(int size:{kSample32,kSample64})failures+=test::run("worker import produces direct stereo via SDK size "+std::to_string(size),[&]{
        test::OwnedWave source;test::BoundaryProbe probe;test::Vst3Harness host(*factory,test::processorClass());auto service=test::session(host.component());auto status=test::import(service,source.path);
        REQUIRE(status.generation);host.setProbe(&probe);test::resetGuards();host.prepare(48000,512,size);double sum=0;EventList events;host.data().outputEvents=&events;
        for(unsigned block=0;block<150;++block){auto context=test::context(block*512);host.data().processContext=&context;REQUIRE(host.process(512)==kResultOk);sum+=test::energy(host,512);}
        REQUIRE(sum>0 && events.getEventCount()==0 && test::guardCounts().clean());auto saved=test::saved(host);
        REQUIRE(saved.hasSample && saved.sample.frames==96000 && saved.media.kind==state::ReferenceKind::ExternalFile && saved.media.location.view()==source.path);
        REQUIRE(saved.region.start==0 && saved.region.end==96000 && saved.slices.count==16);
        REQUIRE(host.processor().getTailSamples()>0 && host.processor().getTailSamples()<=1200u*48000+8);
        host.setProbe(nullptr);
    });
    for(unsigned transition=0;transition<4;++transition)failures+=test::run("stop bypass Panic or missing context ends sound transition "+std::to_string(transition),[&]{
        test::OwnedWave source;test::Vst3Harness host(*factory,test::processorClass());auto service=test::session(host.component());test::import(service,source.path);host.prepare(48000,128,kSample32);
        std::uint64_t position=0;bool sounding=false;
        for(unsigned block=0;block<1000 && !sounding;++block){auto c=test::context(position);host.data().processContext=&c;REQUIRE(host.process(128)==kResultOk);position+=128;sounding=test::energy(host,128)>1e-9;}REQUIRE(sounding);
        ParameterChanges changes(1);int32 index=0;if(transition==1){auto* q=changes.addParameterData(0x205,index);REQUIRE(q && q->addPoint(0,1,index)==kResultOk);host.data().inputParameterChanges=&changes;}
        if(transition==2)service->panic();
        for(unsigned block=0;block<32;++block){auto c=test::context(position,48000,transition!=0);host.data().processContext=transition==3?nullptr:&c;
            REQUIRE(host.process(128)==kResultOk);position+=128;host.data().inputParameterChanges=nullptr;
            if(block>=19)REQUIRE(test::energy(host,128)==0);
        }
    });
    failures+=test::run("successful source swap reaches one coherent state through SDK",[&]{
        test::OwnedWave a,b(4096,8192);test::Vst3Harness host(*factory,test::processorClass());auto service=test::session(host.component());test::import(service,a.path);host.prepare(48000,128,kSample64);
        auto c=test::context(0);host.data().processContext=&c;REQUIRE(host.process(128)==kResultOk);auto prior=test::saved(host);
        test::import(service,b.path);c=test::context(128);REQUIRE(host.process(128)==kResultOk);auto after=test::saved(host);
        REQUIRE(after.sample.audio!=prior.sample.audio && after.media.location.view()==b.path && !after.captured.present);
        REQUIRE(after.region.start==0 && after.region.end==after.sample.frames && after.slices.count==16);
    });
    failures+=test::run("malformed one-channel output validates array length before second pointer",[&]{
        test::Vst3Harness host(*factory,test::processorClass());host.prepare(48000,128,kSample32);test::poison(host,128);
        auto valid=host.data();std::array<float*,1> channel{host.data().outputs[0].channelBuffers32[0]};
        AudioBusBuffers malformed{};malformed.numChannels=1;malformed.channelBuffers32=channel.data();host.data().outputs=&malformed;
        REQUIRE(host.process(128)!=kResultOk);for(unsigned n=0;n<128;++n)REQUIRE(channel[0][n]==0);host.data()=valid;
    });
    failures+=test::run("invalid process descriptors clear bounded supplied outputs and recover",[&]{
        test::Vst3Harness host(*factory,test::processorClass());host.prepare(48000,128,kSample32);auto valid=host.data();test::poison(host,128);
        host.data().numInputs=1;REQUIRE(host.process(128)!=kResultOk);REQUIRE(test::energy(host,128)==0);host.data()=valid;
        test::poison(host,128);host.data().symbolicSampleSize=kSample64; // Buffers remain float: reject before reading with wrong type.
        host.data().numSamples=128;REQUIRE(host.processor().process(host.data())!=kResultOk);host.data()=valid;
        host.prepare(48000,128,kSample32);REQUIRE(host.process(128)==kResultOk && test::energy(host,128)==0);
        host.data().numOutputs=0;host.data().outputs=nullptr;REQUIRE(host.process(0)==kResultOk);host.data()=valid;
    });
    failures+=test::run("paused processing accepts only zero frames on an active processor",[&]{
        test::Vst3Harness host(*factory,test::processorClass());
        host.prepare(48000,128,kSample32);
        REQUIRE(host.processor().setProcessing(false)==kResultOk);
        host.data().numOutputs=0;
        auto* stereo=host.data().outputs;
        host.data().outputs=nullptr;
        REQUIRE(host.process(0)==kResultOk);
        host.data().numOutputs=1;
        host.data().outputs=stereo;
        test::poison(host,128);
        REQUIRE(host.process(128)==kInvalidArgument && test::energy(host,128)==0);
        host.prepare(48000,128,kSample32);
        host.stop();
        host.data().numSamples=0;
        REQUIRE(host.processor().process(host.data())==kInvalidArgument);
    });
    failures+=test::run("oversized frame count clears only the bounded maximum and requires valid setup",[&]{
        test::Vst3Harness host(*factory,test::processorClass());host.prepare(48000,65536,kSample32);test::poison(host,65536);
        host.data().numSamples=INT_MAX;REQUIRE(host.processor().process(host.data())!=kResultOk);REQUIRE(test::energy(host,65536)==0);
        host.prepare(48000,128,kSample32);REQUIRE(host.process(128)==kResultOk);
    });
    for(auto frames:{129,INT_MAX})for(auto size:{kSample32,kSample64})
        failures+=test::run("host frame limit bounds validation and failure silencing",[&,frames,size]{
            test::Vst3Harness host(*factory,test::processorClass());host.prepare(48000,128,size);
            std::array<std::vector<float>,2> storage32;std::array<std::vector<double>,2> storage64;
            std::array<float*,2> pointers32;std::array<double*,2> pointers64;
            for(unsigned c=0;c<2;++c){storage32[c].assign(65537,1);storage64[c].assign(65537,1);pointers32[c]=storage32[c].data();pointers64[c]=storage64[c].data();}
            AudioBusBuffers output{};output.numChannels=2;
            if(size==kSample32)output.channelBuffers32=pointers32.data();else output.channelBuffers64=pointers64.data();
            auto data=host.data();data.outputs=&output;data.numSamples=frames;tresult result;
            test::resetGuards();{test::RealtimeScope guard;result=host.processor().process(data);}
            REQUIRE(result!=kResultOk && test::guardCounts().clean());
            for(unsigned c=0;c<2;++c)for(unsigned i=0;i<65537;++i)
                REQUIRE((size==kSample32?double(storage32[c][i]):storage64[c][i])==(i<128?0:1));
        });
    failures+=test::run("32 and 64 bit SDK paths share the repeatable internal algorithm",[&]{
        test::OwnedWave source;test::Vst3Harness host(*factory,test::processorClass());auto service=test::session(host.component());test::import(service,source.path);
        std::vector<std::array<double,2>> expected(65536);host.prepare(48000,65536,kSample64);auto c=test::context(0);host.data().processContext=&c;
        REQUIRE(host.process(65536)==kResultOk);for(unsigned n=0;n<65536;++n)expected[n]={host.sample64(0,n),host.sample64(1,n)};
        host.prepare(48000,65536,kSample32);host.data().processContext=&c;REQUIRE(host.process(65536)==kResultOk);
        for(unsigned n=0;n<65536;++n)for(unsigned channel=0;channel<2;++channel)REQUIRE(std::abs(host.sample32(channel,n)-expected[n][channel])<=1e-7);
    });
    failures+=test::run("zero-frame notifications retain musical position and saved source bytes",[&]{
        test::OwnedWave source;std::ifstream original(source.path,std::ios::binary);std::string beforeBytes((std::istreambuf_iterator<char>(original)),{});
        test::Vst3Harness host(*factory,test::processorClass());auto service=test::session(host.component());test::import(service,source.path);host.prepare(48000,128,kSample32);
        auto c=test::context(0);host.data().processContext=&c;REQUIRE(host.process(0)==kResultOk);auto before=test::saved(host);
        for(unsigned i=0;i<32;++i)REQUIRE(host.process(0)==kResultOk);auto after=test::saved(host);
        REQUIRE(before.working.engine==after.working.engine && before.working.bridge.nativeTick==after.working.bridge.nativeTick);
        std::ifstream final(source.path,std::ios::binary);std::string afterBytes((std::istreambuf_iterator<char>(final)),{});REQUIRE(afterBytes==beforeBytes);
    });
    failures+=test::run("processor termination joins worker and reclaims assets despite retained service references",[&]{
        test::OwnedWave source;std::shared_ptr<plugin::PluginSession> retained;
        {test::Vst3Harness host(*factory,test::processorClass());retained=test::session(host.component());test::import(retained,source.path);REQUIRE(retained->assetCount()==1);}
        REQUIRE(retained->assetCount()==0 && retained->requestImport(source.path)==0);
    });
    failures+=test::run("Panic wins over initial transport start and pending sample publication",[&]{
        test::OwnedWave source;test::Vst3Harness host(*factory,test::processorClass());auto service=test::session(host.component());test::import(service,source.path);
        service->panic();host.prepare(48000,65536,kSample32);auto c=test::context(0);host.data().processContext=&c;
        REQUIRE(host.process(65536)==kResultOk && test::energy(host,65536)==0);
    });
    failures+=test::run("latency and tail queries are safe concurrently with transport and asset handoff",[&]{
        test::OwnedWave source;test::Vst3Harness host(*factory,test::processorClass());auto service=test::session(host.component());test::import(service,source.path);host.prepare(48000,128,kSample32);
        std::barrier rendezvous(2);std::atomic<bool> done{false};bool processed=true,reported=true;
        std::thread audio([&]{rendezvous.arrive_and_wait();for(unsigned i=0;i<500;++i){auto c=test::context(i*128,48000,i%31!=0);host.data().processContext=&c;
            processed &= host.process(128)==kResultOk;}done.store(true,std::memory_order_release);});
        rendezvous.arrive_and_wait();while(!done.load(std::memory_order_acquire)){
            reported &= host.processor().getLatencySamples()==8 && host.processor().getTailSamples()<=1200u*48000+8;
            std::this_thread::yield();
        }audio.join();REQUIRE(processed && reported);
    });
    failures+=test::run("bounded automation and bypass delivery allocate nothing in the actual process entry",[&]{
        test::BoundaryProbe probe;test::Vst3Harness host(*factory,test::processorClass());host.prepare(48000,128,kSample32);
        ParameterChanges changes(2);int32 index=0;
        auto* gain=changes.addParameterData(0x202,index);REQUIRE(gain);
        for(int p=0;p<959;++p)REQUIRE(gain->addPoint(p*127/958,.5+.3*p/958,index)==kResultOk);
        auto* bypass=changes.addParameterData(0x205,index);REQUIRE(bypass && bypass->addPoint(0,1,index)==kResultOk);
        host.data().inputParameterChanges=&changes;test::resetGuards();host.setProbe(&probe);REQUIRE(host.process(128)==kResultOk);REQUIRE(test::guardCounts().clean());
        host.setProbe(nullptr);host.data().inputParameterChanges=nullptr;
    });
    failures+=test::run("saved automation endpoints match the last delivered normalized values",[&]{
        test::Vst3Harness host(*factory,test::processorClass());host.prepare(48000,128,kSample32);ParameterChanges changes(2);int32 index=0;
        auto* gain=changes.addParameterData(0x202,index);REQUIRE(gain && gain->addPoint(0,.73,index)==kResultOk);
        auto* bypass=changes.addParameterData(0x205,index);REQUIRE(bypass && bypass->addPoint(0,1,index)==kResultOk);
        host.data().inputParameterChanges=&changes;REQUIRE(host.process(128)==kResultOk);host.data().inputParameterChanges=nullptr;auto state=test::saved(host);
        REQUIRE(std::abs(state.working.bridge.automationEndpoints[*plugin::parameterIndex(0x202)]-.73)<1e-12);
        REQUIRE(state.working.bridge.automationEndpoints[*plugin::parameterIndex(0x205)]==1);
    });
    failures+=test::run("host callback exception is contained and supplied audio becomes silence",[&]{
        struct ThrowingChanges:ParameterChanges {int visits=0;int32 PLUGIN_API getParameterCount() override{++visits;throw 42;}} changes;
        test::Vst3Harness host(*factory,test::processorClass());host.prepare(48000,128,kSample32);test::poison(host,128);host.data().inputParameterChanges=&changes;
        REQUIRE(host.process(128)!=kResultOk);REQUIRE(changes.visits==1 && test::energy(host,128)==0);host.data().inputParameterChanges=nullptr;
    });
    return failures?1:0;
}
