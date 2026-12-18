// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginFixture.h"
#include "plugin/Vst3Controller.h"
#include "ui/PluginEditor.h"
#include <thread>
#include <vector>
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
class Handler final:public FObject,public IComponentHandler {
public:
    unsigned gestures{},notifications{},reject{};bool wrongThread=false;
    std::thread::id owner=std::this_thread::get_id();std::vector<int32> flags;
    tresult PLUGIN_API beginEdit(ParamID) override{++gestures;return kResultOk;}
    tresult PLUGIN_API performEdit(ParamID,ParamValue) override{++gestures;return kResultOk;}
    tresult PLUGIN_API endEdit(ParamID) override{++gestures;return kResultOk;}
    tresult PLUGIN_API restartComponent(int32 value) override{
        test::forbidden(test::Forbidden::UI);wrongThread|=owner!=std::this_thread::get_id();flags.push_back(value);++notifications;
        if(reject){--reject;return kResultFalse;}return kResultOk;
    }
    DEFINE_INTERFACES DEF_INTERFACE(IComponentHandler) END_DEFINE_INTERFACES(FObject)
    REFCOUNT_METHODS(FObject)
};
struct Connected {
    HostApplication app;std::unique_ptr<test::Vst3Harness> host;
    IPtr<Handler> handler=owned(new Handler);IPtr<plugin::Vst3Controller> controller=owned(new plugin::Vst3Controller);
    IPtr<IConnectionPoint> peer;std::shared_ptr<plugin::PluginSession> service;
    ProcessContext context=test::context(0,48000,false);std::uint64_t position=0;
    Connected(){auto* factory=GetPluginFactory();host=std::make_unique<test::Vst3Harness>(*factory,test::processorClass());factory->release();
        REQUIRE(controller->initialize(&app)==kResultOk && controller->setComponentHandler(handler)==kResultOk);
        IConnectionPoint* p=nullptr;REQUIRE(host->component().queryInterface(IConnectionPoint::iid,reinterpret_cast<void**>(&p))==kResultOk);peer=owned(p);
        REQUIRE(peer->connect(controller)==kResultOk && controller->connect(peer)==kResultOk);service=controller->session();REQUIRE(service);
        host->prepare(48000,128,kSample32);tick();}
    void tick(unsigned frames=0,bool playing=false){context=test::context(position,48000,playing);host->data().processContext=&context;REQUIRE(host->process(frames)==kResultOk);if(playing)position+=frames;}
    ~Connected(){controller->disconnect(peer);peer->disconnect(controller);controller->setComponentHandler(nullptr);controller->terminate();}
};
juce::Component* child(juce::Component& c,const juce::String& id){if(c.getComponentID()==id)return &c;for(int i=0;i<c.getNumChildComponents();++i)if(auto* found=child(*c.getChildComponent(i),id))return found;return nullptr;}
juce::TextButton& button(juce::Component& c,const char* id){auto* result=dynamic_cast<juce::TextButton*>(child(c,id));REQUIRE(result);return *result;}
juce::String status(juce::Component& c){auto* label=dynamic_cast<juce::Label*>(child(c,"pattern-status"));REQUIRE(label);return label->getText();}
void click(juce::Component& c,const char* id){auto& b=button(c,id);REQUIRE(b.isEnabled() && bool(b.onClick));b.onClick();}
}
int main(){juce::ScopedJuceInitialiser_GUI gui;int failures=0;
    failures+=test::run("momentary pattern buttons expose availability without adding host parameters",[]{
        Connected f;ui::PluginEditor editor(f.service,f.controller->editorGestures());
        REQUIRE(!button(editor,"capture-pattern").isEnabled() && !button(editor,"reset-capture").isEnabled());
        REQUIRE(button(editor,"new-pattern").isEnabled() && status(editor).containsIgnoreCase("none"));REQUIRE(f.controller->getParameterCount()==64);
        for(int32 i=0;i<64;++i){ParameterInfo info;REQUIRE(f.controller->getParameterInfo(i,info)==kResultOk && plugin::findParameter(info.id));}
        test::OwnedWave file;test::import(f.service,file.path);f.tick();editor.poll();REQUIRE(button(editor,"capture-pattern").isEnabled());
        click(editor,"capture-pattern");editor.poll();REQUIRE(status(editor).contains("Available") && button(editor,"reset-capture").isEnabled());
        REQUIRE(f.handler->gestures==0 && f.handler->notifications==0 && test::saved(*f.host).captured.present);
    });
    failures+=test::run("running Capture shows Pending until a complete native boundary is acknowledged",[]{
        Connected f;test::OwnedWave file;test::import(f.service,file.path);f.tick();ui::PluginEditor editor(f.service,f.controller->editorGestures());
        auto before=test::saved(*f.host);f.tick(1,true);click(editor,"capture-pattern");editor.poll();
        REQUIRE(status(editor).contains("Pending") && !button(editor,"reset-capture").isEnabled() && !test::saved(*f.host).captured.present);
        f.tick(1,true);editor.poll();REQUIRE(status(editor).contains("Pending"));f.tick(6,true);editor.poll();
        REQUIRE(status(editor).contains("Available") && !status(editor).contains("Pending") && button(editor,"reset-capture").isEnabled());
        auto after=test::saved(*f.host);REQUIRE(after.captured.controls==before.controls && f.handler->gestures==0 && f.handler->notifications==0);
    });
    failures+=test::run("Reset updates all changed host parameters on the controller thread before another callback",[]{
        Connected f;test::OwnedWave file;test::import(f.service,file.path);f.tick();ui::PluginEditor editor(f.service,f.controller->editorGestures());
        click(editor,"capture-pattern");f.tick();editor.poll();auto baseline=test::saved(*f.host);
        for(const auto& p:plugin::parameters()){
            const double value=p.defaultValue==p.maximum?p.minimum:p.maximum;
            REQUIRE(editor.beginGesture(p.id) && editor.performGesture(p.id,value) && editor.endGesture(p.id));f.tick();editor.poll();
        }
        f.handler->gestures=f.handler->notifications=0;f.handler->flags.clear();click(editor,"reset-capture");
        REQUIRE(f.handler->notifications==1 && !f.handler->wrongThread && (f.handler->flags[0]&kParamValuesChanged));
        for(std::size_t i=0;i<plugin::parameterCount;++i)REQUIRE(f.controller->getParamNormalized(plugin::parameters()[i].id)==*plugin::toNormalized(plugin::parameters()[i].id,baseline.captured.controls.values[i]));
        REQUIRE(test::saved(*f.host).controls==baseline.captured.controls && f.handler->gestures==0);
        test::BoundaryProbe probe;f.host->setProbe(&probe);test::resetGuards();f.tick();REQUIRE(test::guardCounts().clean());f.host->setProbe(nullptr);
        editor.poll();REQUIRE(f.handler->notifications==1 && test::saved(*f.host).captured==baseline.captured);
    });
    failures+=test::run("New Pattern preserves the retained capture and reports working evolution",[]{
        Connected f;test::OwnedWave file;test::import(f.service,file.path);f.tick();ui::PluginEditor editor(f.service,f.controller->editorGestures());
        click(editor,"capture-pattern");f.tick();editor.poll();auto before=test::saved(*f.host);click(editor,"new-pattern");editor.poll();auto after=test::saved(*f.host);
        REQUIRE(after.captured==before.captured && after.controls==before.controls && after.working.latestSeed!=before.working.latestSeed);
        REQUIRE(status(editor).contains("Available") && status(editor).containsIgnoreCase("working"));REQUIRE(f.handler->gestures==0 && f.handler->notifications==0);
    });
    failures+=test::run("Busy Capture does not announce a new baseline",[]{
        Connected f;test::OwnedWave file;test::import(f.service,file.path);f.tick();ui::PluginEditor editor(f.service,f.controller->editorGestures());
        for(unsigned i=0;i<32;++i)REQUIRE(f.service->edit(0x100,double(i)).status==state::AcceptStatus::Accepted);
        auto before=test::saved(*f.host);click(editor,"capture-pattern");editor.poll();REQUIRE(editor.statusText().containsIgnoreCase("busy"));
        REQUIRE(!button(editor,"reset-capture").isEnabled() && !status(editor).contains("Available") && test::saved(*f.host)==before);
    });
    failures+=test::run("a temporarily rejected host refresh is retried off audio without repeating Reset",[]{
        Connected f;test::OwnedWave file;test::import(f.service,file.path);f.tick();ui::PluginEditor editor(f.service,f.controller->editorGestures());
        click(editor,"capture-pattern");f.tick();editor.poll();REQUIRE(editor.beginGesture(0x100) && editor.performGesture(0x100,24) && editor.endGesture(0x100));f.tick();editor.poll();
        f.handler->reject=1;click(editor,"reset-capture");auto reset=test::saved(*f.host);REQUIRE(f.handler->notifications==1);editor.poll();
        REQUIRE(f.handler->notifications==2 && !f.handler->wrongThread && test::saved(*f.host)==reset);editor.poll();REQUIRE(f.handler->notifications==2);
    });
    failures+=test::run("disconnect cancels a pending host refresh",[]{
        Connected f;test::OwnedWave file;test::import(f.service,file.path);f.tick();ui::PluginEditor editor(f.service,f.controller->editorGestures());
        click(editor,"capture-pattern");f.tick();editor.poll();REQUIRE(editor.beginGesture(0x100) && editor.performGesture(0x100,24) && editor.endGesture(0x100));f.tick();editor.poll();
        f.handler->reject=2;click(editor,"reset-capture");REQUIRE(f.handler->notifications==1);REQUIRE(f.controller->disconnect(f.peer)==kResultOk);
        editor.poll();REQUIRE(f.handler->notifications==1);
    });
    failures+=test::run("pattern actions remain visible without overlap at every supported editor size",[]{
        Connected f;test::OwnedWave file;auto* source=std::getenv("MARBLS_EDITOR_SOURCE");test::import(f.service,source?source:file.path);f.tick();ui::PluginEditor editor(f.service,f.controller->editorGestures());
        for(auto size:{juce::Point<int>{640,400},juce::Point<int>{1000,760},juce::Point<int>{1600,1000}}){editor.setSize(size.x,size.y);editor.poll();
            std::array<juce::Rectangle<int>,6> rects;unsigned index=0;
            for(const auto* id:{"import","cancel","capture-pattern","reset-capture","new-pattern","panic"}){auto& b=button(editor,id);auto rect=b.getBounds();REQUIRE(b.isVisible() && rect.getWidth()>=60 && rect.getHeight()>=26 && editor.getLocalBounds().contains(rect));rects[index++]=rect;}
            for(unsigned i=0;i<rects.size();++i)for(unsigned j=i+1;j<rects.size();++j)REQUIRE(!rects[i].intersects(rects[j]));
            if(auto* prefix=std::getenv("MARBLS_PATTERN_PREVIEW")){juce::File output(juce::String(prefix)+"-"+juce::String(size.x)+".png");auto stream=output.createOutputStream();REQUIRE(stream && stream->setPosition(0) && stream->truncate().wasOk());juce::PNGImageFormat png;REQUIRE(png.writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()),*stream));}
        }
    });
    return failures?1:0;
}
