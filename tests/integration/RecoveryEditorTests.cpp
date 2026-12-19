// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginFixture.h"
#include "PortableFixture.h"
#include "plugin/Vst3Processor.h"
#include "plugin/Vst3Controller.h"
#include "state/ProjectCollector.h"
#include "ui/PluginEditor.h"
#include <atomic>
#include <functional>
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
int liveProjectTests(const state::PatchState&,const std::filesystem::path&);
namespace {
using Action=ui::MediaAction;namespace fs=std::filesystem;
void waitFor(const std::function<bool()>& condition){const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(10);
    while(!condition()){REQUIRE(std::chrono::steady_clock::now()<until);std::this_thread::sleep_for(std::chrono::milliseconds(1));}}
double ms(std::chrono::steady_clock::time_point start){return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();}
struct Gate {
    std::atomic<bool> enabled{},reached{},release{},onUi{};std::atomic<sample::ImportStage> target{sample::ImportStage::Publish};
    const std::thread::id ui=std::this_thread::get_id();
    sample::ImportOptions options(){sample::ImportOptions o;o.hooks.context=this;
        o.hooks.checkpoint=[](void* p,sample::ImportStage stage,std::uint64_t,std::uint64_t) noexcept{auto& g=*static_cast<Gate*>(p);
            if(!g.enabled || stage!=g.target.load())return;g.onUi=std::this_thread::get_id()==g.ui;g.reached=true;
            const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(3);
            while(!g.release && std::chrono::steady_clock::now()<until)std::this_thread::sleep_for(std::chrono::milliseconds(1));};return o;}
};
struct Host {
    std::unique_ptr<test::Vst3Harness> host;std::shared_ptr<plugin::PluginSession> service;
    explicit Host(sample::ImportOptions o={}){auto processor=owned(new plugin::Vst3Processor(o));host=std::make_unique<test::Vst3Harness>(processor);service=test::session(host->component());}
    void restore(const state::PatchState& patch){auto bytes=test::encoded(patch);MemoryStream input(bytes.data(),bytes.size());REQUIRE(host->component().setState(&input)==kResultOk);}
    void ready(){waitFor([&]{auto s=service->importStatus().stage;return s==sample::ImportStage::Ready || s==sample::ImportStage::Failed || s==sample::ImportStage::TimedOut;});
        auto status=service->importStatus();if(status.stage!=sample::ImportStage::Ready)std::cerr<<status.status.message<<'\n';REQUIRE(status.stage==sample::ImportStage::Ready);}
    state::PatchState saved(){return test::saved(*host);}
};
bool choose(ui::PluginEditor& editor,Action action,const fs::path& path){return editor.chosenMedia(action,juce::File(path.string()));}
juce::Component* child(juce::Component& parent,const char* id){if(parent.getComponentID()==id)return &parent;for(int i=0;i<parent.getNumChildComponents();++i)if(auto* c=child(*parent.getChildComponent(i),id))return c;return nullptr;}
void pending(ui::PluginEditor& editor){waitFor([&]{editor.poll();return editor.overwritePending();});}
void snapshot(ui::PluginEditor& editor,const char* state){if(const auto* prefix=std::getenv("MARBLS_RECOVERY_PREVIEW")){
    const auto old=editor.getBounds();for(auto size:{juce::Point<int>{640,400},juce::Point<int>{1000,760}}){editor.setSize(size.x,size.y);editor.poll();
        juce::File file(juce::String(prefix)+"-"+state+"-"+juce::String(size.x)+".png");auto output=file.createOutputStream();REQUIRE(output && output->setPosition(0) && output->truncate().wasOk());
        juce::PNGImageFormat png;REQUIRE(png.writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()),*output));}
    editor.setBounds(old);editor.poll();
}}
class Handler final:public FObject,public IComponentHandler {
public:
    unsigned notifications{},edits{};bool wrongThread=false;std::thread::id ui=std::this_thread::get_id();
    tresult PLUGIN_API beginEdit(ParamID) override{++edits;return kResultOk;}
    tresult PLUGIN_API performEdit(ParamID,ParamValue) override{++edits;return kResultOk;}
    tresult PLUGIN_API endEdit(ParamID) override{++edits;return kResultOk;}
    tresult PLUGIN_API restartComponent(int32 flags) override{wrongThread|=std::this_thread::get_id()!=ui;REQUIRE(flags&kParamValuesChanged);++notifications;return kResultOk;}
    DEFINE_INTERFACES DEF_INTERFACE(IComponentHandler) END_DEFINE_INTERFACES(FObject)
    REFCOUNT_METHODS(FObject)
};
struct Controller {
    HostApplication app;IPtr<Handler> handler=owned(new Handler);IPtr<plugin::Vst3Controller> controller=owned(new plugin::Vst3Controller);IPtr<IConnectionPoint> peer;
    explicit Controller(Host& h){REQUIRE(controller->initialize(&app)==kResultOk && controller->setComponentHandler(handler)==kResultOk);IConnectionPoint* p=nullptr;
        REQUIRE(h.host->component().queryInterface(IConnectionPoint::iid,reinterpret_cast<void**>(&p))==kResultOk);peer=owned(p);REQUIRE(peer->connect(controller)==kResultOk && controller->connect(peer)==kResultOk);}
    ~Controller(){controller->disconnect(peer);peer->disconnect(controller);controller->setComponentHandler(nullptr);controller->terminate();}
};
}
int main(){juce::ScopedJuceInitialiser_GUI gui;int failures=0;
    for(bool changed:{false,true})failures+=test::run(changed?"Changed Sample explicitly reports silence and recovery actions":"Missing Sample explicitly reports silence and recovery actions",[&]{
        test::portable::Rig source;auto patch=source.before;if(changed){auto bytes=test::portable::read(source.original);bytes.back()^=std::byte{1};test::portable::write(source.original,bytes);}else fs::remove(source.original);
        Host h;h.restore(patch);ui::PluginEditor editor(h.service);editor.poll();
        REQUIRE(editor.statusText().containsIgnoreCase(changed?"changed sample":"missing sample"));REQUIRE(editor.statusText().containsIgnoreCase("silent"));
        REQUIRE(editor.statusText().containsIgnoreCase("relink") && editor.statusText().containsIgnoreCase("replace"));
        snapshot(editor,changed?"changed":"missing");
        REQUIRE(!editor.displayedPreview().generation && editor.displayedPreview().identity==patch.sample);
        h.host->prepare(48000,128,kSample32);test::BoundaryProbe probe;h.host->setProbe(&probe);test::resetGuards();
        for(unsigned n=0;n<20;++n){auto c=test::context(n*128);h.host->data().processContext=&c;test::poison(*h.host,128);REQUIRE(h.host->process(128)==kResultOk && test::energy(*h.host,128)==0);}
        REQUIRE(test::guardCounts().clean());h.host->setProbe(nullptr);REQUIRE(h.saved().captured==patch.captured);
    });
    failures+=test::run("media actions have an accessible menu and distinct overwrite controls",[]{
        auto service=std::make_shared<plugin::PluginSession>();ui::PluginEditor editor(service);
        auto* menu=dynamic_cast<juce::TextButton*>(child(editor,"media-actions"));REQUIRE(menu && menu->getButtonText().contains("Media") && menu->onClick);
        REQUIRE(child(editor,"confirm-overwrite") && child(editor,"decline-overwrite"));REQUIRE(!child(editor,"confirm-overwrite")->isVisible());
    });
    failures+=test::run("all cancelled chooser results preserve current instance and do not queue work",[]{
        Host h;test::OwnedWave wave;test::import(h.service,wave.path);const auto before=h.saved();ui::PluginEditor editor(h.service);auto request=editor.request();
        for(auto action:{Action::Replace,Action::Relink,Action::Collect,Action::ProjectFolder,Action::SavePortable,Action::LoadPortable}){
            REQUIRE(!editor.chosenMedia(action,juce::File{}));REQUIRE(editor.request()==request && h.saved()==before);}
        REQUIRE(!editor.confirmOverwrite(true) && !editor.confirmOverwrite(false));
    });
    failures+=test::run("matching Relink retains capture and reports an external reference",[]{
        test::portable::Rig source;auto copy=source.owned/"moved.wav";fs::copy_file(source.original,copy);fs::remove(source.original);
        Host h;h.restore(source.before);ui::PluginEditor editor(h.service);REQUIRE(choose(editor,Action::Relink,copy));h.ready();editor.poll();
        REQUIRE(h.saved().captured==source.before.captured && h.saved().sample==source.before.sample);REQUIRE(editor.displayedPreview().generation);
        REQUIRE(editor.metadataText().containsIgnoreCase("external reference") && !editor.statusText().containsIgnoreCase("missing"));
    });
    failures+=test::run("wrong Relink retains silent recovery patch and offers intentional Replace",[]{
        test::portable::Rig source;fs::remove(source.original);test::OwnedWave other;Host h;h.restore(source.before);auto before=h.saved();ui::PluginEditor editor(h.service);
        REQUIRE(choose(editor,Action::Relink,other.path));waitFor([&]{return h.service->importStatus().stage==sample::ImportStage::Failed;});editor.poll();
        REQUIRE(h.saved()==before && !editor.displayedPreview().generation);REQUIRE(editor.statusText().containsIgnoreCase("replace") && editor.statusText().containsIgnoreCase("match"));
    });
    failures+=test::run("explicit Replace changes only this sample and clears source-dependent capture",[]{
        test::portable::Rig source;Host h,other;h.restore(source.before);other.restore(source.before);auto untouched=other.saved();test::OwnedWave wave;ui::PluginEditor editor(h.service);
        REQUIRE(choose(editor,Action::Replace,wave.path));h.ready();editor.poll();REQUIRE(h.saved().sample!=source.before.sample && !h.saved().captured.present && other.saved()==untouched);
    });
    failures+=test::run("Collect stays asynchronous and announces Save the Live Set only after reference commit",[]{
        test::portable::Rig source;Gate gate;Host h(gate.options()),other;test::import(h.service,source.original.string());test::import(other.service,source.original.string());auto before=h.saved(),untouched=other.saved();ui::PluginEditor editor(h.service);
        gate.enabled=true;auto started=std::chrono::steady_clock::now();REQUIRE(choose(editor,Action::Collect,source.owned));REQUIRE(ms(started)<100);waitFor([&]{return gate.reached.load();});
        editor.poll();REQUIRE(!gate.onUi && !editor.statusText().containsIgnoreCase("save the live set") && h.saved()==before);
        gate.release=true;h.ready();editor.poll();REQUIRE(h.saved().media.kind==state::ReferenceKind::ProjectRelative && other.saved()==untouched);
        REQUIRE(editor.metadataText().containsIgnoreCase("project-relative") && editor.statusText().containsIgnoreCase("save the live set"));
        REQUIRE(editor.statusText().containsIgnoreCase("this instance"));
        snapshot(editor,"collected");
    });
    failures+=test::run("missing transport context does not hide collection progress or save instructions",[]{
        test::portable::Rig source;Gate gate;Host h(gate.options());test::import(h.service,source.original.string());
        h.host->prepare(48000,128,kSample32);h.host->data().processContext=nullptr;REQUIRE(h.host->process(128)==kResultOk);
        ui::PluginEditor editor(h.service);editor.poll();REQUIRE(editor.statusText().containsIgnoreCase("tempo or position"));
        gate.enabled=true;REQUIRE(choose(editor,Action::Collect,source.owned));waitFor([&]{return gate.reached.load();});
        editor.poll();REQUIRE(editor.statusText().containsIgnoreCase("collecting"));
        gate.release=true;h.ready();editor.poll();REQUIRE(editor.statusText().containsIgnoreCase("save the live set"));
    });
    failures+=test::run("cancelling Collect before commit retains the previous reference and responsive controls",[]{
        test::portable::Rig source;Gate gate;Host h(gate.options());test::import(h.service,source.original.string());const auto before=h.saved();ui::PluginEditor editor(h.service);
        gate.enabled=true;REQUIRE(choose(editor,Action::Collect,source.owned));waitFor([&]{return gate.reached.load();});auto start=std::chrono::steady_clock::now();editor.cancelImport();
        REQUIRE(ms(start)<100 && h.service->importStatus().stage==sample::ImportStage::Cancelled);editor.panic();gate.release=true;
        std::this_thread::sleep_for(std::chrono::milliseconds(30));editor.poll();REQUIRE(h.saved()==before && !editor.statusText().containsIgnoreCase("save the live set"));
    });
    failures+=test::run("invalid collection destination shows failure without a portability claim",[]{
        test::portable::Rig source;Host h;test::import(h.service,source.original.string());const auto before=h.saved();ui::PluginEditor editor(h.service);
        REQUIRE(choose(editor,Action::Collect,source.original));waitFor([&]{return h.service->importStatus().stage==sample::ImportStage::Failed;});editor.poll();
        REQUIRE(h.saved()==before && !editor.statusText().containsIgnoreCase("save the live set"));REQUIRE(editor.metadataText().containsIgnoreCase("external reference"));
    });
    failures+=test::run("late Set location only repairs the same missing project restore",[]{
        test::portable::Rig source;auto old=source.owned/"project",moved=source.owned/"moved";fs::create_directory(old);
        state::ProjectCollector collector(source.assets,*source.coordinator);
        REQUIRE(collector.collect(old.string(),source.generation));
        auto patch=source.saved();fs::rename(old,moved);
        REQUIRE(liveProjectTests(patch,moved)==0);
        using Recovery=plugin::PluginSession::ProjectRecovery;
        Host h;h.restore(patch);
        const auto request=h.service->importStatus().request;
        REQUIRE(h.service->importStatus().availability==sample::MediaAvailability::Missing);
        REQUIRE(h.service->recoverProject(request+1,moved.string())==Recovery::Rejected);
        const auto changes=h.service->stateChangeCount();
        REQUIRE(h.service->recoverProject(request,moved.string())==Recovery::Queued);h.ready();
        REQUIRE(h.service->stateChangeCount()==changes);
        REQUIRE(h.service->importStatus().availability==sample::MediaAvailability::Playable);
        auto saved=h.saved();REQUIRE(saved.sample==patch.sample && saved.captured==patch.captured);
        REQUIRE(saved.media.rootHint.view()==fs::canonical(moved).string());
        REQUIRE(h.service->recoverProject(request,moved.string())==Recovery::Rejected);
        auto path=moved/fs::path(patch.media.location.view());
        auto bytes=test::portable::read(path);bytes.back()^=std::byte{1};test::portable::write(path,bytes);
        Host mismatch;mismatch.restore(patch);
        REQUIRE(mismatch.service->recoverProject(mismatch.service->importStatus().request,moved.string())==Recovery::Queued);
        waitFor([&]{return mismatch.service->importStatus().stage==sample::ImportStage::Failed;});
        REQUIRE(mismatch.service->preview().availability==sample::MediaAvailability::Changed);
        REQUIRE(!mismatch.service->preview().generation && mismatch.saved()==patch);
        Host changed;changed.restore(saved);
        REQUIRE(changed.service->importStatus().availability==sample::MediaAvailability::Changed);
        REQUIRE(changed.service->recoverProject(changed.service->importStatus().request,moved.string())==Recovery::Rejected);
    });
    failures+=test::run("explicit project-folder selection recovers moved project media without replacing capture",[]{
        test::portable::Rig source;auto old=source.owned/"project",moved=source.owned/"moved";fs::create_directory(old);
        state::ProjectCollector collector(source.assets,*source.coordinator);REQUIRE(collector.collect(old.string(),source.generation));auto patch=source.saved();fs::rename(old,moved);
        Host h;h.restore(patch);ui::PluginEditor editor(h.service);REQUIRE(choose(editor,Action::ProjectFolder,moved));h.ready();editor.poll();
        const auto saved=h.saved();REQUIRE(saved.captured==patch.captured && saved.media.kind==state::ReferenceKind::ProjectRelative && saved.media.rootHint.view()==fs::canonical(moved).string());
        REQUIRE(editor.metadataText().containsIgnoreCase("project-relative") && editor.statusText().containsIgnoreCase("save the live set"));
    });
    failures+=test::run("portable Load runs off UI and publishes complete bounded waveform and reference",[]{
        test::portable::Rig source;test::portable::fixture(source);Gate gate;gate.target=sample::ImportStage::Decode;gate.enabled=true;Host h(gate.options());ui::PluginEditor editor(h.service);
        auto start=std::chrono::steady_clock::now();REQUIRE(choose(editor,Action::LoadPortable,source.destination));REQUIRE(ms(start)<100);waitFor([&]{return gate.reached.load();});
        editor.poll();REQUIRE(!gate.onUi && !editor.displayedPreview().generation && !editor.statusText().containsIgnoreCase("ready"));gate.release=true;h.ready();editor.poll();
        REQUIRE(h.saved().sample==source.before.sample && h.saved().captured==source.before.captured && editor.displayedPreview().pointCount>0 && editor.displayedPreview().pointCount<=2048);
        REQUIRE(editor.metadataText().containsIgnoreCase("portable") && h.saved().media.kind==state::ReferenceKind::PortablePayload);
    });
    failures+=test::run("cancelled portable Load preserves prior patch and preview before cleanup completes",[]{
        test::portable::Rig source;test::portable::fixture(source);Gate gate;gate.target=sample::ImportStage::Decode;Host h(gate.options());test::OwnedWave wave;test::import(h.service,wave.path);auto before=h.saved();ui::PluginEditor editor(h.service);auto previous=editor.displayedPreview().generation;
        gate.enabled=true;REQUIRE(choose(editor,Action::LoadPortable,source.destination));waitFor([&]{return gate.reached.load();});auto start=std::chrono::steady_clock::now();editor.cancelImport();REQUIRE(ms(start)<100);
        editor.poll();REQUIRE(h.saved()==before && editor.displayedPreview().generation==previous && editor.statusText().containsIgnoreCase("cancel"));gate.release=true;
    });
    failures+=test::run("corrupt portable Load reports failure while preserving the previous usable patch",[]{
        test::portable::Rig source;test::portable::fixture(source);auto bytes=test::portable::read(source.destination);bytes.back()^=std::byte{1};test::portable::write(source.destination,bytes);
        Host h;test::OwnedWave wave;test::import(h.service,wave.path);auto before=h.saved();ui::PluginEditor editor(h.service);REQUIRE(choose(editor,Action::LoadPortable,source.destination));
        waitFor([&]{return h.service->importStatus().stage==sample::ImportStage::Failed;});editor.poll();REQUIRE(h.saved()==before && editor.statusText().containsIgnoreCase("portable"));
    });
    failures+=test::run("portable Save reports durable output without changing current external reference",[]{
        test::portable::Rig source;Gate gate;Host h(gate.options());test::import(h.service,source.original.string());const auto before=h.saved();ui::PluginEditor editor(h.service);
        gate.enabled=true;REQUIRE(choose(editor,Action::SavePortable,source.destination));waitFor([&]{return gate.reached.load();});editor.poll();
        REQUIRE(!editor.statusText().containsIgnoreCase("saved portable") && h.saved()==before);gate.release=true;h.ready();editor.poll();
        REQUIRE(editor.statusText().containsIgnoreCase("saved portable") && editor.metadataText().containsIgnoreCase("external reference") && h.saved()==before);
        state::PortableReader reader;REQUIRE(reader.open(source.destination.string())==state::PresetError::None && reader.patch()->sample==before.sample);
    });
    for(bool confirm:{false,true})failures+=test::run(confirm?"explicit confirmed overwrite publishes only the inspected destination":"declined overwrite leaves destination bytes and patch intact",[&]{
        test::portable::Rig source;test::portable::fixture(source);const auto original=test::portable::read(source.destination);Host h;test::OwnedWave wave;test::import(h.service,wave.path);const auto before=h.saved();ui::PluginEditor editor(h.service);
        REQUIRE(choose(editor,Action::SavePortable,source.destination));pending(editor);REQUIRE(test::portable::read(source.destination)==original && h.saved()==before);
        REQUIRE(editor.statusText().containsIgnoreCase("replace") && editor.statusText().contains(juce::String(source.destination.filename().string())));
        snapshot(editor,"overwrite");
        REQUIRE(editor.confirmOverwrite(confirm));if(confirm){h.ready();state::PortableReader r;REQUIRE(r.open(source.destination.string())==state::PresetError::None && r.patch()->sample==before.sample);}
        else REQUIRE(test::portable::read(source.destination)==original);editor.poll();REQUIRE(!editor.overwritePending() && h.saved()==before);
    });
    failures+=test::run("destination changed after overwrite prompt rejects stale authorization",[]{
        test::portable::Rig source;test::portable::fixture(source);Host h;test::import(h.service,source.original.string());ui::PluginEditor editor(h.service);
        REQUIRE(choose(editor,Action::SavePortable,source.destination));pending(editor);auto foreign=test::portable::read(source.destination);foreign.back()^=std::byte{1};test::portable::write(source.destination,foreign);
        REQUIRE(editor.confirmOverwrite(true));waitFor([&]{return h.service->importStatus().stage==sample::ImportStage::Failed;});editor.poll();REQUIRE(test::portable::read(source.destination)==foreign);
        REQUIRE(editor.statusText().containsIgnoreCase("changed") || editor.statusText().containsIgnoreCase("conflict"));
    });
    failures+=test::run("a newer import invalidates an outstanding overwrite prompt",[]{
        test::portable::Rig source;test::portable::fixture(source);const auto original=test::portable::read(source.destination);Host h;test::import(h.service,source.original.string());ui::PluginEditor editor(h.service);
        REQUIRE(choose(editor,Action::SavePortable,source.destination));pending(editor);test::OwnedWave wave;REQUIRE(choose(editor,Action::Replace,wave.path));h.ready();editor.poll();
        REQUIRE(!editor.overwritePending() && !editor.confirmOverwrite(true) && test::portable::read(source.destination)==original);
    });
    failures+=test::run("confirmed overwrite cannot replace the original source audio",[]{
        test::portable::Rig source;const auto original=test::portable::read(source.original);Host h;test::import(h.service,source.original.string());ui::PluginEditor editor(h.service);
        REQUIRE(choose(editor,Action::SavePortable,source.original));pending(editor);REQUIRE(editor.confirmOverwrite(true));waitFor([&]{return h.service->importStatus().stage==sample::ImportStage::Failed;});editor.poll();
        REQUIRE(test::portable::read(source.original)==original && editor.statusText().containsIgnoreCase("different"));
    });
    failures+=test::run("an accepted portable Load survives closing and reopening the editor",[]{
        test::portable::Rig source;test::portable::fixture(source);Gate gate;gate.target=sample::ImportStage::Decode;gate.enabled=true;Host h(gate.options());
        {ui::PluginEditor editor(h.service);REQUIRE(choose(editor,Action::LoadPortable,source.destination));waitFor([&]{return gate.reached.load();});}
        gate.release=true;h.ready();ui::PluginEditor reopened(h.service);reopened.poll();REQUIRE(reopened.displayedPreview().generation && reopened.metadataText().containsIgnoreCase("portable"));
    });
    for(bool newerJob:{false,true})failures+=test::run(newerJob?"portable parameter refresh survives a newer job before the first editor poll":"portable load refreshes all host parameters off audio before the next callback",[&]{
        test::portable::Rig source;source.before.controls.values[*plugin::parameterIndex(0x100)]=24;test::portable::fixture(source);Host h;Controller connected(h);ui::PluginEditor editor(h.service,connected.controller->editorGestures());
        REQUIRE(choose(editor,Action::LoadPortable,source.destination));h.ready();
        if(newerJob){REQUIRE(h.service->requestMedia(sample::MediaOperation::SavePortable,(source.owned/"second.marbls").string()));h.ready();}
        editor.poll();for(std::size_t i=0;i<plugin::parameterCount;++i)REQUIRE(connected.controller->getParamNormalized(plugin::parameters()[i].id)==*plugin::toNormalized(plugin::parameters()[i].id,source.before.controls.values[i]));
        REQUIRE(connected.handler->notifications==1 && !connected.handler->wrongThread && connected.handler->edits==0);editor.poll();REQUIRE(connected.handler->notifications==1);
    });
    failures+=test::run("cancelled confirmed save rolls back destination and retains edits made during I/O",[]{
        test::portable::Rig source;test::portable::fixture(source);const auto original=test::portable::read(source.destination);Gate gate;Host h(gate.options());test::OwnedWave wave;test::import(h.service,wave.path);ui::PluginEditor editor(h.service);
        REQUIRE(choose(editor,Action::SavePortable,source.destination));pending(editor);gate.enabled=true;REQUIRE(editor.confirmOverwrite(true));waitFor([&]{return gate.reached.load();});
        auto start=std::chrono::steady_clock::now();REQUIRE(h.service->edit(0x100,24).status==state::AcceptStatus::Accepted);REQUIRE(ms(start)<100);auto before=h.saved();
        editor.cancelImport();gate.release=true;waitFor([&]{return test::portable::read(source.destination)==original;});editor.poll();
        REQUIRE(h.saved()==before && editor.statusText().containsIgnoreCase("cancel") && !editor.statusText().containsIgnoreCase("saved portable"));
    });
    failures+=test::run("collection containment failure after publication cannot advertise success",[]{
        test::portable::Rig source;Gate gate;Host h(gate.options());test::import(h.service,source.original.string());auto before=h.saved();ui::PluginEditor editor(h.service);
        gate.enabled=true;REQUIRE(choose(editor,Action::Collect,source.owned));waitFor([&]{return gate.reached.load();});fs::rename(source.owned/"Samples",source.owned/"moved-samples");gate.release=true;
        waitFor([&]{return h.service->importStatus().stage==sample::ImportStage::Failed;});editor.poll();REQUIRE(h.saved()==before && !editor.statusText().containsIgnoreCase("save the live set"));
    });
    failures+=test::run("Panic remains bounded during a portable save lease and superseding replacement",[]{
        test::portable::Rig source;test::OwnedWave wave;Gate gate;Host h(gate.options());test::import(h.service,wave.path);h.host->prepare(48000,128,kSample32);
        std::uint64_t position=0;auto process=[&]{auto context=test::context(position);h.host->data().processContext=&context;REQUIRE(h.host->process(128)==kResultOk);position+=128;};
        bool heard=false;for(unsigned n=0;n<1000 && !heard;++n){process();heard=test::energy(*h.host,128)>0;}REQUIRE(heard);
        ui::PluginEditor editor(h.service);gate.enabled=true;REQUIRE(choose(editor,Action::SavePortable,source.destination));waitFor([&]{return gate.reached.load();});
        test::BoundaryProbe probe;h.host->setProbe(&probe);
        struct ClearProbe{test::Vst3Harness& host;~ClearProbe(){host.setProbe(nullptr);}} clearProbe{*h.host};
        test::resetGuards();editor.panic();unsigned silentAt=0;
        for(unsigned n=1;n<=20;++n){process();if(!silentAt && test::energy(*h.host,128)==0)silentAt=n*128;}
        REQUIRE(silentAt && silentAt<=2400 && test::guardCounts().clean());h.host->setProbe(nullptr);
        const auto replacement=h.service->requestImport(wave.path);REQUIRE(replacement && h.service->assetCount()<=2);gate.release=true;h.ready();
        REQUIRE(h.service->importStatus().request==replacement && h.service->assetCount()<=2);process();REQUIRE(test::energy(*h.host,128)==0);
        REQUIRE(test::saved(*h.host).pendingIntentCount<=32);
    });
    return failures?1:0;
}
