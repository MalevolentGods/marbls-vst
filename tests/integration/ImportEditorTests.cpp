// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginFixture.h"
#include "plugin/Vst3Controller.h"
#include "ui/PluginEditor.h"
#include <atomic>
#include <functional>
#include "public.sdk/source/vst/hosting/connectionproxy.h"
#include "CloningConnection.h"
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
void waitFor(std::function<bool()> condition){auto until=std::chrono::steady_clock::now()+std::chrono::seconds(10);
    while(!condition()){REQUIRE(std::chrono::steady_clock::now()<until);std::this_thread::sleep_for(std::chrono::milliseconds(1));}}
struct Gate {
    const std::thread::id ui=std::this_thread::get_id();
    std::atomic<bool> reached{},release{},onUi{};
    sample::ImportOptions options(){sample::ImportOptions value;value.hooks.context=this;
        value.hooks.checkpoint=[](void* p,sample::ImportStage stage,std::uint64_t,std::uint64_t) noexcept{
            auto& gate=*static_cast<Gate*>(p);if(stage!=sample::ImportStage::Decode)return;
            gate.onUi.store(std::this_thread::get_id()==gate.ui);gate.reached.store(true);
            auto until=std::chrono::steady_clock::now()+std::chrono::seconds(3);
            while(!gate.release.load() && std::chrono::steady_clock::now()<until)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        };return value;}
};
double elapsedMs(std::chrono::steady_clock::time_point start){return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();}
}
int main(){juce::ScopedJuceInitialiser_GUI gui;int failures=0;auto* factory=GetPluginFactory();
    failures+=test::run("SDK host rejects oversize without callbacks and resumes valid replacement",[]{
        test::OwnedWave wave,oversized;test::Vst3Harness host(*GetPluginFactory(),test::processorClass());
        host.prepare(48000,128,Steinberg::Vst::kSample32);
        auto context=test::context(0,48000,false);host.data().processContext=&context;
        auto service=test::session(host.component());test::import(service,wave.path);
        REQUIRE(host.process(128)==Steinberg::kResultOk);
        test::import(service,wave.path);REQUIRE(service->assetCount()==2);
        const auto baseline=service->preview().generation;
        std::filesystem::resize_file(oversized.path,2ull*1024*1024*1024+1);
        REQUIRE(service->requestImport(oversized.path));
        auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
        while(service->importStatus().stage!=sample::ImportStage::Failed){
            REQUIRE(std::chrono::steady_clock::now()<deadline);std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        REQUIRE(service->importStatus().status.error==sample::ImportError::SourceLimit);
        REQUIRE(service->preview().generation==baseline && service->assetCount()==2);
        REQUIRE(service->requestImport(wave.path));
        while(service->importStatus().stage!=sample::ImportStage::Retirement){
            REQUIRE(std::chrono::steady_clock::now()<deadline);std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        REQUIRE(service->assetCount()==2 && service->importStatus().decodedFrames==0);
        while(service->importStatus().stage!=sample::ImportStage::Ready){
            REQUIRE(std::chrono::steady_clock::now()<deadline);
            REQUIRE(host.process(128)==Steinberg::kResultOk);std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        REQUIRE(service->preview().generation!=baseline);host.stop();
    });
    failures+=test::run("chooser completion acknowledges through service and decodes on worker",[]{
        test::OwnedWave file;Gate gate;auto service=std::make_shared<plugin::PluginSession>(gate.options());ui::PluginEditor editor(service);
        auto start=std::chrono::steady_clock::now();REQUIRE(editor.chosenFile(juce::File(file.path)));auto acknowledgedMs=elapsedMs(start);
        std::cout<<"UI import acknowledgement ms: "<<acknowledgedMs<<'\n';REQUIRE(acknowledgedMs<100);
        REQUIRE(editor.request()!=0 && editor.statusText().containsIgnoreCase("loading"));
        waitFor([&]{return gate.reached.load();});REQUIRE(!gate.onUi.load());gate.release=true;
        waitFor([&]{return service->importStatus().stage==sample::ImportStage::Ready;});editor.poll();
        REQUIRE(editor.statusText().containsIgnoreCase("ready"));REQUIRE(editor.displayedPreview().request==editor.request());
    });
    failures+=test::run("Finder accepts one file and rejects multiple without superseding",[]{
        test::OwnedWave file;auto service=std::make_shared<plugin::PluginSession>();ui::PluginEditor editor(service);
        juce::StringArray one{juce::String(file.path)},two{juce::String(file.path),juce::String(file.path)};
        REQUIRE(editor.isInterestedInFileDrag(one));REQUIRE(!editor.isInterestedInFileDrag(two));REQUIRE(!editor.isInterestedInFileDrag({}));
        editor.filesDropped(one,0,0);auto id=editor.request();REQUIRE(id!=0);editor.filesDropped(two,0,0);
        REQUIRE(service->importStatus().request==id && editor.statusText().containsIgnoreCase("one file"));
    });
    failures+=test::run("metadata and bounded waveform match published audio without a PCM lease",[]{
        test::OwnedWave file;auto service=std::make_shared<plugin::PluginSession>();auto imported=test::import(service,file.path);
        ui::PluginEditor editor(service);editor.poll();const auto& preview=editor.displayedPreview();
        REQUIRE(preview.request==imported.request && preview.generation==imported.generation);
        REQUIRE(preview.identity.frames==96000 && preview.identity.rate==48000 && preview.identity.layout==state::Layout::LeftRight);
        REQUIRE(preview.path.view()==file.path && preview.pointCount==375 && preview.pointCount<=2048);
        for(unsigned i=0;i<preview.pointCount;++i){REQUIRE(preview.points[i].maximum==.25f && preview.points[i].minimum==-.125f);}
        REQUIRE(editor.metadataText().contains("2.000 s") && editor.metadataText().contains("stereo") && editor.metadataText().contains("48000"));
        REQUIRE(editor.metadataText().contains(juce::File(file.path).getFileName()));
    });
    failures+=test::run("cancel acknowledges before blocked decoder cleanup and retains prior preview",[]{
        test::OwnedWave file;Gate gate;auto service=std::make_shared<plugin::PluginSession>(gate.options());gate.release=true;test::import(service,file.path);
        ui::PluginEditor editor(service);editor.poll();auto previous=editor.displayedPreview();gate.release=false;gate.reached=false;
        REQUIRE(editor.chosenFile(juce::File(file.path)));waitFor([&]{return gate.reached.load();});
        auto start=std::chrono::steady_clock::now();editor.cancelImport();auto cancelledMs=elapsedMs(start);
        std::cout<<"UI cancel acknowledgement ms with blocked decode: "<<cancelledMs<<'\n';REQUIRE(cancelledMs<100);
        REQUIRE(editor.statusText().containsIgnoreCase("cancel") && service->importStatus().stage==sample::ImportStage::Cancelled);
        editor.poll();REQUIRE(editor.displayedPreview().request==previous.request);gate.release=true;
    });
    failures+=test::run("accepted job survives editor destruction and reopens with metadata",[]{
        test::OwnedWave file;Gate gate;auto service=std::make_shared<plugin::PluginSession>(gate.options());std::uint64_t id=0;
        {ui::PluginEditor editor(service);REQUIRE(editor.chosenFile(juce::File(file.path)));id=editor.request();waitFor([&]{return gate.reached.load();});}
        REQUIRE(service->importStatus().request==id && service->importStatus().stage!=sample::ImportStage::Cancelled);gate.release=true;
        waitFor([&]{return service->importStatus().stage==sample::ImportStage::Ready;});ui::PluginEditor reopened(service);reopened.poll();
        REQUIRE(reopened.displayedPreview().request==id && reopened.metadataText().contains(juce::File(file.path).getFileName()));
    });
    failures+=test::run("editor has 30 Hz timer and failure status retains prepared sample",[]{
        test::OwnedWave file;auto service=std::make_shared<plugin::PluginSession>();test::import(service,file.path);ui::PluginEditor editor(service);editor.poll();
        REQUIRE(editor.pollInterval()==1000/30);auto prior=editor.displayedPreview();
        REQUIRE(editor.chosenFile(juce::File("/tmp/marbls-intentionally-missing-source")));
        waitFor([&]{return service->importStatus().stage==sample::ImportStage::Failed;});editor.poll();
        REQUIRE(editor.statusText().containsIgnoreCase("readable") && editor.displayedPreview().request==prior.request);
        REQUIRE(editor.pollCount()>=2);
    });
    failures+=test::run("audio publishes bounded playheads and Panic works through editor",[&]{
        test::OwnedWave file;test::BoundaryProbe probe;test::Vst3Harness host(*factory,test::processorClass());auto service=test::session(host.component());test::import(service,file.path);
        ui::PluginEditor editor(service);host.prepare(48000,128,kSample32);host.setProbe(&probe);test::resetGuards();bool found=false;std::uint64_t position=0;
        for(unsigned i=0;i<1000 && !found;++i){auto c=test::context(position);host.data().processContext=&c;REQUIRE(host.process(128)==kResultOk);position+=128;editor.poll();
            auto runtime=editor.displayedRuntime();REQUIRE(runtime.playheadCount<=24);found=runtime.playheadCount>0;
            if(found){REQUIRE(runtime.sequence>0 && runtime.region.end==96000 && runtime.slices.count==16 && runtime.playing);
                for(unsigned n=0;n<runtime.playheadCount;++n){auto p=runtime.playheads[n];REQUIRE(p.lane==1 && p.sourceFrame>=0 && p.sourceFrame<96000 && p.generation==runtime.generation);}}
        }REQUIRE(found);editor.panic();REQUIRE(editor.statusText().containsIgnoreCase("panic"));
        for(unsigned i=0;i<20;++i){auto c=test::context(position);host.data().processContext=&c;REQUIRE(host.process(128)==kResultOk);position+=128;}editor.poll();
        REQUIRE(editor.displayedRuntime().playheadCount==0 && editor.displayedRuntime().suspended && test::energy(host,128)==0);
        REQUIRE(test::guardCounts().clean());host.setProbe(nullptr);
    });
    failures+=test::run("SDK controller creates Cocoa editor and rejects alternate view names",[&]{
        test::Vst3Harness host(*factory,test::processorClass());auto controller=owned(new plugin::Vst3Controller);HostApplication app;REQUIRE(controller->initialize(&app)==kResultOk);
        IConnectionPoint* raw=nullptr;REQUIRE(host.component().queryInterface(IConnectionPoint::iid,reinterpret_cast<void**>(&raw))==kResultOk);auto component=owned(raw);
        REQUIRE(component->connect(controller)==kResultOk && controller->connect(component)==kResultOk);auto view=owned(controller->createView(ViewType::kEditor));REQUIRE(view);
        REQUIRE(view->isPlatformTypeSupported(kPlatformTypeNSView)==kResultTrue && view->isPlatformTypeSupported("HWND")==kResultFalse);
        ViewRect bounds;REQUIRE(view->getSize(&bounds)==kResultOk && bounds.getWidth()>=640 && bounds.getHeight()>=400);
        REQUIRE(!controller->createView("invalid"));view=nullptr;REQUIRE(controller->disconnect(component)==kResultOk && component->disconnect(controller)==kResultOk);REQUIRE(controller->terminate()==kResultOk);
    });
    for(bool controllerFirst:{false,true})failures+=test::run("SDK connection proxies deliver the instance service in either order",[&]{
        test::Vst3Harness host(*factory,test::processorClass());auto controller=owned(new plugin::Vst3Controller);HostApplication app;REQUIRE(controller->initialize(&app)==kResultOk);
        IConnectionPoint* raw=nullptr;REQUIRE(host.component().queryInterface(IConnectionPoint::iid,reinterpret_cast<void**>(&raw))==kResultOk);auto component=owned(raw);
        auto processorProxy=owned(new ConnectionProxy(component));auto controllerProxy=owned(new ConnectionProxy(controller));
        if(controllerFirst){REQUIRE(controllerProxy->connect(component)==kResultOk);REQUIRE(processorProxy->connect(controller)==kResultOk);}
        else{REQUIRE(processorProxy->connect(controller)==kResultOk);REQUIRE(controllerProxy->connect(component)==kResultOk);}
        REQUIRE(controller->session()==test::session(host.component()));auto view=owned(controller->createView(ViewType::kEditor));REQUIRE(view);view=nullptr;
        REQUIRE(controllerProxy->disconnect() && processorProxy->disconnect());REQUIRE(!controller->session());REQUIRE(controller->terminate()==kResultOk);
    });
    for(bool controllerFirst:{false,true})for(bool deferred:{false,true})failures+=test::run("attribute-copying host attaches isolated services in either connection order",[&]{
        test::Vst3Harness host(*factory,test::processorClass()),other(*factory,test::processorClass());
        auto controller=owned(new plugin::Vst3Controller);HostApplication app;REQUIRE(controller->initialize(&app)==kResultOk);
        IConnectionPoint* raw=nullptr;REQUIRE(host.component().queryInterface(IConnectionPoint::iid,reinterpret_cast<void**>(&raw))==kResultOk);auto component=owned(raw);
        auto processorProxy=owned(new test::CloningConnection(component)),controllerProxy=owned(new test::CloningConnection(controller));
        processorProxy->deferred=controllerProxy->deferred=deferred;
        if(controllerFirst){REQUIRE(controllerProxy->connect(component)==kResultOk);REQUIRE(processorProxy->connect(controller)==kResultOk);}
        else{REQUIRE(processorProxy->connect(controller)==kResultOk);REQUIRE(controllerProxy->connect(component)==kResultOk);}
        for(unsigned i=0;i<16;++i){const bool a=processorProxy->pump(),b=controllerProxy->pump();if(!a&&!b)break;}
        REQUIRE(controller->session()==test::session(host.component()));REQUIRE(controller->session()!=test::session(other.component()));
        auto view=owned(controller->createView(ViewType::kEditor));REQUIRE(view);view=nullptr;
        auto stale=processorProxy->lastReply;REQUIRE(stale);
        REQUIRE(controllerProxy->disconnect() && processorProxy->disconnect());REQUIRE(!controller->session());
        REQUIRE(controller->notify(stale)!=kResultOk && !controller->session());
        // A delayed reply from the old connection must not attach a new one.
        REQUIRE(controllerProxy->connect(component)==kResultOk);REQUIRE(controller->notify(stale)!=kResultOk && !controller->session());
        REQUIRE(processorProxy->connect(controller)==kResultOk);
        for(unsigned i=0;i<16;++i){const bool a=processorProxy->pump(),b=controllerProxy->pump();if(!a&&!b)break;}
        REQUIRE(controller->session()==test::session(host.component()));
        REQUIRE(controllerProxy->disconnect() && processorProxy->disconnect());REQUIRE(controller->terminate()==kResultOk);
    });
    failures+=test::run("connection rendezvous is weak, revocable and rejects malformed tokens",[]{
        auto service=std::make_shared<plugin::PluginSession>();std::weak_ptr<plugin::PluginSession> weak=service;
        plugin::SessionToken expired{};
        {plugin::SessionRegistration registration(service);expired=registration.token();REQUIRE(plugin::resolveSession(expired)==service);
            service.reset();REQUIRE(weak.expired() && !plugin::resolveSession(expired));}
        REQUIRE(!plugin::resolveSession(expired));
        service=std::make_shared<plugin::PluginSession>();plugin::SessionRegistration registration(service);
        auto live=registration.token();registration.remove();REQUIRE(!plugin::resolveSession(live));
        auto message=owned<IMessage>(new HostMessage);plugin::SessionToken token{};
        REQUIRE(!plugin::readSessionToken(message,plugin::serviceTokenKey,token));
        for(unsigned length:{0u,1u,15u,17u,32u}){std::array<std::uint8_t,32> bytes{};bytes.fill(7);
            message->getAttributes()->setBinary(plugin::serviceTokenKey,bytes.data(),length);
            REQUIRE(!plugin::readSessionToken(message,plugin::serviceTokenKey,token));}
        message->getAttributes()->setBinary(plugin::serviceTokenKey,token.data(),token.size());
        REQUIRE(!plugin::readSessionToken(message,plugin::serviceTokenKey,token));
    });
    failures+=test::run("long waveform uses bounded hierarchy and preserves peaks",[]{
        test::OwnedWave file(8192,-4096,1440000);auto service=std::make_shared<plugin::PluginSession>();test::import(service,file.path);auto preview=service->preview();
        REQUIRE(preview.pointCount<=2048 && preview.framesPerPoint==1024 && preview.pointCount==1407);
        REQUIRE(preview.identity.frames==1440000);for(unsigned i=0;i<preview.pointCount;++i)REQUIRE(preview.points[i].minimum==-.125f && preview.points[i].maximum==.25f);
    });
    failures+=test::run("concurrent audio publication and repeated editor polling remain bounded",[&]{
        test::OwnedWave file;test::BoundaryProbe probe;test::Vst3Harness host(*factory,test::processorClass());auto service=test::session(host.component());test::import(service,file.path);
        host.prepare(48000,128,kSample32);host.setProbe(&probe);test::resetGuards();std::atomic<bool> done{},failed{};
        std::thread audio([&]{for(unsigned i=0;i<1000;++i){auto c=test::context(i*128);host.data().processContext=&c;if(host.process(128)!=kResultOk)failed=true;}done=true;});
        std::uint64_t last=0;bool monotonic=true,bounded=true;
        while(!done.load()){ui::PluginEditor editor(service);for(unsigned i=0;i<4;++i){editor.poll();auto value=editor.displayedRuntime();monotonic&=value.sequence>=last;last=value.sequence;bounded&=value.playheadCount<=24;}
            std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        audio.join();REQUIRE(!failed && monotonic && bounded && last>0 && test::guardCounts().clean());host.setProbe(nullptr);
    });
    factory->release();return failures?1:0;
}
