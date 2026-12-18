// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginFixture.h"
#include "PortableFixture.h"
#include "plugin/Vst3Controller.h"
#include "plugin/Vst3Processor.h"
#include "ui/PluginEditor.h"
#include <CoreFoundation/CoreFoundation.h>
#include <atomic>
#include <functional>
using namespace marbls;
using namespace Steinberg;
using namespace Steinberg::Vst;
namespace {
class Handler final : public FObject, public IComponentHandler, public IComponentHandler2 {
public:
    unsigned dirtyCalls{},edits{},reject{};
    bool supportsDirty=true,wrongThread=false,cleared=false;
    std::thread::id ui=std::this_thread::get_id();
    std::function<void()> onDirty;
    tresult PLUGIN_API beginEdit(ParamID) override { ++edits;return kResultOk; }
    tresult PLUGIN_API performEdit(ParamID,ParamValue) override { ++edits;return kResultOk; }
    tresult PLUGIN_API endEdit(ParamID) override { ++edits;return kResultOk; }
    tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }
    tresult PLUGIN_API setDirty(TBool value) override {
        test::forbidden(test::Forbidden::UI);
        wrongThread|=ui!=std::this_thread::get_id();cleared|=!value;++dirtyCalls;
        if(onDirty)onDirty();
        if(reject){--reject;return kResultFalse;}return kResultOk;
    }
    tresult PLUGIN_API requestOpenEditor(FIDString) override { return kResultOk; }
    tresult PLUGIN_API startGroupEdit() override { return kResultOk; }
    tresult PLUGIN_API finishGroupEdit() override { return kResultOk; }
    tresult PLUGIN_API queryInterface(const TUID iid,void** object) override {
        if(FUnknownPrivate::iidEqual(iid,IComponentHandler2::iid)){
            if(!supportsDirty){*object=nullptr;return kNoInterface;}
            *object=static_cast<IComponentHandler2*>(this);addRef();return kResultOk;
        }
        QUERY_INTERFACE(iid,object,IComponentHandler::iid,IComponentHandler)
        return FObject::queryInterface(iid,object);
    }
    REFCOUNT_METHODS(FObject)
};
void pump() { CFRunLoopRunInMode(kCFRunLoopDefaultMode,0.12,false); }
void waitFor(const std::function<bool()>& predicate) {
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(10);
    while(!predicate()){REQUIRE(std::chrono::steady_clock::now()<until);std::this_thread::sleep_for(std::chrono::milliseconds(1));}
}
struct Gate {
    std::atomic<bool> enabled{},reached{},release{};
    sample::ImportOptions options() {
        sample::ImportOptions result;result.hooks.context=this;
        result.hooks.checkpoint=[](void* context,sample::ImportStage stage,std::uint64_t,std::uint64_t) noexcept {
            auto& gate=*static_cast<Gate*>(context);
            if(!gate.enabled || stage!=sample::ImportStage::Publish)return;
            gate.reached=true;
            const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(3);
            while(!gate.release && std::chrono::steady_clock::now()<until)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        };return result;
    }
};
struct Connected {
    HostApplication app;
    std::unique_ptr<test::Vst3Harness> host;
    IPtr<Handler> handler=owned(new Handler);
    IPtr<plugin::Vst3Controller> controller=owned(new plugin::Vst3Controller);
    IPtr<IConnectionPoint> peer;
    std::shared_ptr<plugin::PluginSession> service;
    explicit Connected(sample::ImportOptions options={}) {
        auto processor=owned(new plugin::Vst3Processor(options));host=std::make_unique<test::Vst3Harness>(processor);
        REQUIRE(controller->initialize(&app)==kResultOk && controller->setComponentHandler(handler)==kResultOk);
        IConnectionPoint* connection=nullptr;
        REQUIRE(host->component().queryInterface(IConnectionPoint::iid,reinterpret_cast<void**>(&connection))==kResultOk);
        peer=owned(connection);REQUIRE(peer->connect(controller)==kResultOk && controller->connect(peer)==kResultOk);
        service=controller->session();REQUIRE(service);
    }
    ~Connected() { controller->disconnect(peer);peer->disconnect(controller);controller->setComponentHandler(nullptr);controller->terminate(); }
    void ready() {
        waitFor([&]{auto stage=service->importStatus().stage;return stage==sample::ImportStage::Ready || stage==sample::ImportStage::Failed;});
        REQUIRE(service->importStatus().stage==sample::ImportStage::Ready);
    }
    void tick() {
        auto context=test::context(0,48000,false);host->data().processContext=&context;
        REQUIRE(host->process(0)==kResultOk);host->data().processContext=nullptr;
    }
    void cleanImport(const std::string& path) {
        test::import(service,path);pump();handler->dirtyCalls=0;
        host->prepare(48000,128,kSample32);tick();
    }
};
}
int main() {
    juce::ScopedJuceInitialiser_GUI gui;int failures=0;
    failures+=test::run("successful import dirties the host once with immediately savable media",[]{
        Connected f;test::OwnedWave wave;ui::PluginEditor editor(f.service,f.controller->editorGestures());
        bool savedNewMedia=false;f.handler->onDirty=[&]{savedNewMedia=test::saved(*f.host).media.location.view()==wave.path;};
        test::import(f.service,wave.path);editor.poll();pump();
        REQUIRE(f.handler->dirtyCalls==1 && savedNewMedia && !f.handler->wrongThread && !f.handler->cleared && f.handler->edits==0);
        editor.poll();pump();REQUIRE(f.handler->dirtyCalls==1);
    });
    failures+=test::run("import finishing after editor closure still dirties the host on its UI thread",[]{
        Gate gate;gate.enabled=true;Connected f(gate.options());test::OwnedWave wave;
        {ui::PluginEditor editor(f.service,f.controller->editorGestures());REQUIRE(editor.chosenFile(juce::File(wave.path)));waitFor([&]{return gate.reached.load();});}
        pump();REQUIRE(f.handler->dirtyCalls==0);gate.release=true;f.ready();pump();
        REQUIRE(f.handler->dirtyCalls==1 && !f.handler->wrongThread);
    });
    failures+=test::run("newer failed request cannot hide a completed import dirty notification",[]{
        Connected f;test::OwnedWave wave;test::import(f.service,wave.path);
        REQUIRE(f.service->requestImport(wave.path+"-missing"));waitFor([&]{return f.service->importStatus().stage==sample::ImportStage::Failed;});
        pump();REQUIRE(f.handler->dirtyCalls==1 && test::saved(*f.host).media.location.view()==wave.path);
    });
    failures+=test::run("failed and cancelled imports never dirty an unchanged patch",[]{
        Gate gate;Connected f(gate.options());test::OwnedWave wave;f.cleanImport(wave.path);auto before=test::saved(*f.host);
        REQUIRE(f.service->requestImport(wave.path+"-missing"));waitFor([&]{return f.service->importStatus().stage==sample::ImportStage::Failed;});pump();
        REQUIRE(f.handler->dirtyCalls==0 && test::saved(*f.host)==before);
        gate.enabled=true;const auto request=f.service->requestImport(wave.path);REQUIRE(request);waitFor([&]{return gate.reached.load();});
        REQUIRE(f.service->cancelImport(request));gate.release=true;pump();REQUIRE(f.handler->dirtyCalls==0 && test::saved(*f.host)==before);
    });
    failures+=test::run("accepted saved editor actions dirty without fake automation or audio callbacks",[]{
        Connected f;test::OwnedWave wave;f.cleanImport(wave.path);
        const std::function<state::Accepted()> actions[]={
            [&]{return f.service->setRegion({100,90000});},[&]{return f.service->setSliceCount(8);},
            [&]{return f.service->moveBoundary(1,13000);},[&]{return f.service->capturePattern();},
            [&]{return f.service->newPattern();},[&]{return f.service->resetToCapture();}};
        unsigned expected=0;
        for(const auto& action:actions){REQUIRE(action().status==state::AcceptStatus::Accepted);pump();REQUIRE(f.handler->dirtyCalls==++expected);f.tick();}
        REQUIRE(f.handler->edits==0 && !f.handler->wrongThread && !f.handler->cleared);
        test::BoundaryProbe probe;f.host->setProbe(&probe);test::resetGuards();f.tick();REQUIRE(test::guardCounts().clean());f.host->setProbe(nullptr);
    });
    failures+=test::run("rejected edits audition Panic and parameter gestures do not add dirty callbacks",[]{
        Connected f;test::OwnedWave wave;f.cleanImport(wave.path);
        REQUIRE(f.service->setRegion({1,1}).status!=state::AcceptStatus::Accepted);
        REQUIRE(f.service->resetToCapture().status!=state::AcceptStatus::Accepted);
        REQUIRE(f.service->audition(0));f.service->panic();
        auto gestures=f.controller->editorGestures();REQUIRE(gestures.begin(0x100) && gestures.perform(0x100,12) && gestures.end(0x100));pump();
        REQUIRE(f.handler->dirtyCalls==0 && f.handler->edits==3);
    });
    failures+=test::run("busy state command does not dirty the host",[]{
        Connected f;test::OwnedWave wave;f.cleanImport(wave.path);
        for(unsigned i=0;i<32;++i)REQUIRE(f.service->edit(0x100,double(i)).status==state::AcceptStatus::Accepted);
        REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Busy);pump();REQUIRE(f.handler->dirtyCalls==0);
    });
    failures+=test::run("host restoration stays clean and is distinct from interactive portable load",[]{
        test::portable::Rig source;test::portable::fixture(source);Connected f;
        auto bytes=test::encoded(source.before);MemoryStream input(bytes.data(),bytes.size());
        REQUIRE(f.host->component().setState(&input)==kResultOk);pump();REQUIRE(f.handler->dirtyCalls==0);
        MemoryStream controllerInput(bytes.data(),bytes.size());REQUIRE(f.controller->setComponentState(&controllerInput)==kResultOk);pump();REQUIRE(f.handler->dirtyCalls==0);
        f.host->prepare(48000,128,kSample32);f.tick();
        REQUIRE(f.service->requestMedia(sample::MediaOperation::LoadPortable,source.destination.string()));f.ready();pump();
        REQUIRE(f.handler->dirtyCalls==1 && test::saved(*f.host).media.kind==state::ReferenceKind::PortablePayload);
    });
    failures+=test::run("collection and matching relink dirty while portable save leaves the patch clean",[]{
        test::portable::Rig source;Connected f;f.cleanImport(source.original.string());
        REQUIRE(f.service->requestMedia(sample::MediaOperation::SavePortable,source.destination.string()));f.ready();pump();REQUIRE(f.handler->dirtyCalls==0);
        REQUIRE(f.service->requestMedia(sample::MediaOperation::Collect,source.owned.string()));f.ready();pump();
        REQUIRE(f.handler->dirtyCalls==1 && test::saved(*f.host).media.kind==state::ReferenceKind::ProjectRelative);f.tick();
        REQUIRE(f.service->requestRelink(source.original.string()));f.ready();pump();REQUIRE(f.handler->dirtyCalls==2);
    });
    failures+=test::run("rejected dirty notification retries without repeating the state change",[]{
        Connected f;test::OwnedWave wave;f.handler->reject=1;test::import(f.service,wave.path);const auto before=test::saved(*f.host);
        pump();REQUIRE(f.handler->dirtyCalls==2 && test::saved(*f.host)==before);pump();REQUIRE(f.handler->dirtyCalls==2);
    });
    failures+=test::run("missing optional handler is safe and a later handler receives pending changes",[]{
        Connected f;test::OwnedWave wave;f.handler->supportsDirty=false;
        REQUIRE(f.controller->setComponentHandler(nullptr)==kResultOk && f.controller->setComponentHandler(f.handler)==kResultOk);
        test::import(f.service,wave.path);pump();REQUIRE(f.handler->dirtyCalls==0 && f.handler->edits==0);
        f.handler->supportsDirty=true;REQUIRE(f.controller->setComponentHandler(nullptr)==kResultOk && f.controller->setComponentHandler(f.handler)==kResultOk);
        pump();REQUIRE(f.handler->dirtyCalls==1);
    });
    failures+=test::run("disconnect stops pending notifications and instances remain independent",[]{
        Connected f,other;test::OwnedWave wave;test::import(f.service,wave.path);
        REQUIRE(f.controller->disconnect(f.peer)==kResultOk);pump();REQUIRE(f.handler->dirtyCalls==0 && other.handler->dirtyCalls==0);
    });
    return failures?1:0;
}
