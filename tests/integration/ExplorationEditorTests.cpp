// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginFixture.h"
#include "plugin/Vst3Controller.h"
#include "ui/PluginEditor.h"
#include "ui/WaveformView.h"
#include <vector>
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
struct Gesture {char kind;ParamID id;double value{};};
class Handler final:public FObject,public IComponentHandler {
public:
    std::vector<Gesture> events;
    tresult PLUGIN_API beginEdit(ParamID id) override{events.push_back({'B',id});return kResultOk;}
    tresult PLUGIN_API performEdit(ParamID id,ParamValue value) override{events.push_back({'P',id,value});return kResultOk;}
    tresult PLUGIN_API endEdit(ParamID id) override{events.push_back({'E',id});return kResultOk;}
    tresult PLUGIN_API restartComponent(int32) override{return kResultOk;}
    DEFINE_INTERFACES DEF_INTERFACE(IComponentHandler) END_DEFINE_INTERFACES(FObject)
    REFCOUNT_METHODS(FObject)
};
struct Connected {
    HostApplication app;
    std::unique_ptr<test::Vst3Harness> host;
    IPtr<Handler> handler=owned(new Handler);
    IPtr<plugin::Vst3Controller> controller=owned(new plugin::Vst3Controller);
    IPtr<IConnectionPoint> peer;
    std::shared_ptr<plugin::PluginSession> service;
    ProcessContext context=test::context(0,48000,false);
    Connected(){auto* factory=GetPluginFactory();host=std::make_unique<test::Vst3Harness>(*factory,test::processorClass());factory->release();
        REQUIRE(controller->initialize(&app)==kResultOk);REQUIRE(controller->setComponentHandler(handler)==kResultOk);
        IConnectionPoint* p=nullptr;REQUIRE(host->component().queryInterface(IConnectionPoint::iid,reinterpret_cast<void**>(&p))==kResultOk);peer=owned(p);
        REQUIRE(peer->connect(controller)==kResultOk && controller->connect(peer)==kResultOk);service=controller->session();REQUIRE(service);
        host->prepare(48000,128,kSample32);host->data().processContext=&context;REQUIRE(host->process(0)==kResultOk);
    }
    void tick(int frames=0){REQUIRE(host->process(frames)==kResultOk);}
    ~Connected(){controller->disconnect(peer);peer->disconnect(controller);controller->setComponentHandler(nullptr);controller->terminate();}
};
juce::Component* child(juce::Component& c,const juce::String& id){if(c.getComponentID()==id)return &c;for(int i=0;i<c.getNumChildComponents();++i)if(auto* match=child(*c.getChildComponent(i),id))return match;return nullptr;}
void screenshot(juce::Component& component,const juce::String& suffix,float scale=1){
    if(auto* prefix=std::getenv("MARBLS_EXPLORATION_PREVIEW")){juce::File output(juce::String(prefix)+suffix+".png");auto stream=output.createOutputStream();REQUIRE(stream && stream->setPosition(0) && stream->truncate().wasOk());
        juce::PNGImageFormat png;REQUIRE(png.writeImageToStream(component.createComponentSnapshot(component.getLocalBounds(),true,scale),*stream));}
}
juce::MouseEvent mouse(juce::Component& c,juce::Point<float> point,juce::Point<float> down,bool dragged=false,int modifiers=0){auto now=juce::Time::getCurrentTime();return {juce::Desktop::getInstance().getMainMouseSource(),point,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier|modifiers),1,0,0,0,0,&c,&c,now,down,now,1,dragged};}
}
int main(){juce::ScopedJuceInitialiser_GUI gui;int failures=0;
    failures+=test::run("idle footer leaves room below the artwork toggle without a recording prompt",[]{
        Connected f;
        ui::PluginEditor editor(f.service,f.controller->editorGestures());
        auto* toggle=child(editor,"animate-artwork");
        auto* workspace=child(editor,"workspace");
        REQUIRE(toggle && workspace);
        for(auto size:{juce::Point<int>{640,400},juce::Point<int>{1000,760}}){
            editor.setSize(size.x,size.y);
            editor.poll();
            REQUIRE(editor.statusText().isEmpty());
            REQUIRE(size.y-toggle->getBottom()>=10);
            REQUIRE(size.y-workspace->getBottom()<=(size.x<900?78:58));
            REQUIRE(child(editor,"pattern-status")->getY()==toggle->getY());
            screenshot(editor,"-idle-"+juce::String(size.x));
        }
    });
    failures+=test::run("beat controls show choices and enable the interval only in Beat mode",[]{
        Connected f;ui::PluginEditor editor(f.service,f.controller->editorGestures());
        auto* mode=dynamic_cast<juce::ComboBox*>(editor.controlComponent(0x32c));auto* interval=dynamic_cast<juce::ComboBox*>(editor.controlComponent(0x32d));
        REQUIRE(mode && interval && mode->getNumItems()==3 && interval->getNumItems()==6 && !interval->isEnabled());
        mode->setSelectedItemIndex(1,juce::sendNotificationSync);f.tick();editor.poll();REQUIRE(interval->isEnabled());
        interval->setSelectedItemIndex(0,juce::sendNotificationSync);f.tick();editor.poll();REQUIRE(test::saved(*f.host).controls.values[*plugin::parameterIndex(0x32d)]==.125);
        mode->setSelectedItemIndex(2,juce::sendNotificationSync);f.tick();editor.poll();REQUIRE(!interval->isEnabled());
    });
    failures+=test::run("polyphony widget controls audition admission and live voice display",[]{
        Connected f;test::OwnedWave file;test::import(f.service,file.path);f.tick();ui::PluginEditor editor(f.service,f.controller->editorGestures());
        auto* polyphony=dynamic_cast<juce::ComboBox*>(editor.controlComponent(0x32b));REQUIRE(polyphony);
        polyphony->setSelectedItemIndex(0,juce::sendNotificationSync);f.tick();editor.poll();
        REQUIRE(test::saved(*f.host).controls.values[*plugin::parameterIndex(0x32b)]==1);
        REQUIRE(editor.auditionSlice(2) && editor.auditionSlice(2));f.tick(128);editor.poll();
        REQUIRE(editor.displayedRuntime().playheadCount==1 && editor.displayedRuntime().overloads==1);
        auto* lane=dynamic_cast<juce::Label*>(child(editor,"lane-feedback-2"));REQUIRE(lane && lane->getText().contains("1 / 1 voices"));
    });
    failures+=test::run("all 64 widgets expose exact ranges defaults and enum entries",[]{
        Connected f;ui::PluginEditor editor(f.service,f.controller->editorGestures());REQUIRE(f.controller->getParameterCount()==64);
        for(const auto& p:plugin::parameters()){auto* c=editor.controlComponent(p.id);REQUIRE(c && c->getName().isNotEmpty());
            if(p.choiceCount){auto* box=dynamic_cast<juce::ComboBox*>(c);REQUIRE(box && box->getNumItems()==p.choiceCount);
                for(unsigned i=0;i<p.choiceCount;++i)REQUIRE(box->getItemText(i)==juce::String(p.choices[i].data(),p.choices[i].size()));
                REQUIRE(p.choiceValues[box->getSelectedItemIndex()]==p.defaultValue);
            }else{auto* slider=dynamic_cast<juce::Slider*>(c);REQUIRE(slider && slider->getMinimum()==p.minimum && slider->getMaximum()==p.maximum && slider->getValue()==p.defaultValue);}
        }
        auto* memory=dynamic_cast<juce::ComboBox*>(editor.controlComponent(0x107));REQUIRE(memory && memory->getTooltip().contains(juce::String::fromUTF8("Déjà Vu")));
        auto* deja=dynamic_cast<juce::Slider*>(editor.controlComponent(0x105));REQUIRE(deja && deja->getTooltip().containsIgnoreCase("shuffle"));
        REQUIRE(!editor.controlComponent(0x206) && !editor.controlComponent(0x400));
    });
    failures+=test::run("every control gestures through SDK and revisioned immediate save",[]{
        Connected f;ui::PluginEditor editor(f.service,f.controller->editorGestures());
        for(const auto& p:plugin::parameters()){f.handler->events.clear();auto value=p.defaultValue==p.maximum?p.minimum:p.maximum;
            REQUIRE(editor.beginGesture(p.id) && editor.performGesture(p.id,value) && editor.endGesture(p.id));
            auto& events=f.handler->events;REQUIRE(events.size()==3 && events[0].kind=='B' && events[1].kind=='P' && events[2].kind=='E');
            for(auto event:events)REQUIRE(event.id==p.id);REQUIRE(events[1].value==*plugin::toNormalized(p.id,value));
            auto pending=test::saved(*f.host);REQUIRE(pending.controls.values[*plugin::parameterIndex(p.id)]==value && pending.pendingIntentCount==1);
            f.tick();auto applied=test::saved(*f.host);REQUIRE(applied.pendingIntentCount==0 && applied.controls.values[*plugin::parameterIndex(p.id)]==value);
        }
    });
    failures+=test::run("invalid and busy gestures leave state and host perform notifications intact",[]{
        Connected f;ui::PluginEditor editor(f.service,f.controller->editorGestures());auto before=test::saved(*f.host);
        REQUIRE(!editor.beginGesture(0x999) && !editor.performGesture(0x202,-9) && !editor.endGesture(0x202));
        REQUIRE(editor.beginGesture(0x202));REQUIRE(!editor.beginGesture(0x202));REQUIRE(!editor.performGesture(0x202,NAN) && !editor.performGesture(0x202,1));REQUIRE(editor.endGesture(0x202));
        REQUIRE(test::saved(*f.host)==before && f.handler->events.size()==2 && f.handler->events[0].kind=='B' && f.handler->events[1].kind=='E');
        for(unsigned i=0;i<32;++i)REQUIRE(f.service->edit(0x202,-12).status==state::AcceptStatus::Accepted);before=test::saved(*f.host);f.handler->events.clear();
        REQUIRE(editor.beginGesture(0x202) && !editor.performGesture(0x202,-3) && editor.endGesture(0x202));
        REQUIRE(test::saved(*f.host)==before && f.handler->events.size()==2);
        REQUIRE(f.controller->setParamNormalized(0x202,NAN)!=kResultOk && f.controller->setParamNormalized(0x999,.5)!=kResultOk);
    });
    failures+=test::run("actual slider and nonuniform enum callbacks deliver balanced gestures",[]{
        Connected f;ui::PluginEditor editor(f.service,f.controller->editorGestures());
        auto* slider=dynamic_cast<juce::Slider*>(editor.controlComponent(0x202));REQUIRE(slider);slider->setValue(-7,juce::sendNotificationSync);
        REQUIRE(f.handler->events.size()==3 && f.handler->events[1].id==0x202);f.tick();f.handler->events.clear();
        auto* loop=dynamic_cast<juce::ComboBox*>(editor.controlComponent(0x106));REQUIRE(loop);loop->setSelectedItemIndex(8,juce::sendNotificationSync);
        REQUIRE(f.handler->events.size()==3 && f.handler->events[1].id==0x106);REQUIRE(test::saved(*f.host).controls.values[*plugin::parameterIndex(0x106)]==10);
        f.tick();f.handler->events.clear();{ui::PluginEditor second(f.service,f.controller->editorGestures());REQUIRE(second.beginGesture(0x203));}
        REQUIRE(f.handler->events.size()==2 && f.handler->events.back().kind=='E');
    });
    failures+=test::run("region and count actions preserve controls and stay outside host automation",[]{
        Connected f;test::OwnedWave file;test::import(f.service,file.path);f.tick();ui::PluginEditor editor(f.service,f.controller->editorGestures());auto before=test::saved(*f.host);
        REQUIRE(editor.editRegion({100,103}));f.tick();editor.poll();REQUIRE(editor.editSliceCount(64));f.tick();editor.poll();auto saved=test::saved(*f.host);
        REQUIRE(saved.region==state::Region{100,103} && saved.slices.requested==64 && saved.slices.count==3);
        REQUIRE(!editor.editRegion({5,5}) && !editor.editSliceCount(0) && !editor.editBoundary(0,20));REQUIRE(test::saved(*f.host)==saved);
        REQUIRE(editor.editRegion({100,90000}));f.tick();editor.poll();saved=test::saved(*f.host);
        REQUIRE(saved.slices.count==64 && saved.controls==before.controls && saved.working.engine==before.working.engine && f.handler->events.empty());
    });
    failures+=test::run("waveform mouse drags edit region handles and clamp interior boundaries",[]{
        Connected f;test::OwnedWave file;test::import(f.service,file.path);f.tick();ui::PluginEditor editor(f.service,f.controller->editorGestures());
        auto* wave=dynamic_cast<ui::WaveformView*>(child(editor,"waveform"));REQUIRE(wave && wave->getWidth()>100);
        auto plot=wave->getLocalBounds().toFloat().reduced(16,26);auto x=[&](double frame){return plot.getX()+float(frame/96000)*plot.getWidth();};
        juce::Point<float> down{x(18000),plot.getCentreY()},to{x(30000),plot.getCentreY()};wave->mouseDown(mouse(*wave,down,down));wave->mouseDrag(mouse(*wave,to,down,true));wave->mouseUp(mouse(*wave,to,down,true));
        f.tick();editor.poll();auto saved=test::saved(*f.host);REQUIRE(saved.slices.boundaries[3]==23999);
        down={x(0),plot.getY()-10};to={x(12000),plot.getY()-10};wave->mouseDown(mouse(*wave,down,down));wave->mouseDrag(mouse(*wave,to,down,true));wave->mouseUp(mouse(*wave,to,down,true));
        f.tick();editor.poll();saved=test::saved(*f.host);REQUIRE(std::abs(double(saved.region.start)-12000)<=1 && saved.region.end==96000 && state::validGeometry(saved.sample,saved.region,saved.slices));REQUIRE(f.handler->events.empty());
    });
    failures+=test::run("audition action and controls follow stopped transport and bounded lane feedback",[]{
        Connected f;test::OwnedWave file;test::import(f.service,file.path);f.tick();ui::PluginEditor editor(f.service,f.controller->editorGestures());auto before=test::saved(*f.host);
        for(unsigned i=0;i<32;++i)REQUIRE(editor.auditionSlice(2));REQUIRE(!editor.auditionSlice(2));f.tick(128);editor.poll();
        auto runtime=editor.displayedRuntime();REQUIRE(runtime.playheadCount==8 && runtime.overloads==24 && !runtime.playing && runtime.midiVoices==0);
        auto* lane=dynamic_cast<juce::Label*>(child(editor,"lane-feedback-2"));auto* overload=dynamic_cast<juce::Label*>(child(editor,"overload"));REQUIRE(lane && lane->getText().contains("8") && lane->getText().contains("X2") && overload && overload->getText().contains("24"));
        REQUIRE(test::saved(*f.host).working.engine==before.working.engine && f.handler->events.empty());
        f.context=test::context(0);f.tick(128);editor.poll();REQUIRE(!editor.auditionSlice(2));auto* button=dynamic_cast<juce::TextButton*>(child(editor,"audition"));REQUIRE(button && !button->isEnabled());
        REQUIRE(sizeof(runtime)<8192 && runtime.playheadCount<=runtime.playheads.size());
    });
    failures+=test::run("host automation refreshes controls without emitting UI gestures",[]{
        Connected f;ui::PluginEditor editor(f.service,f.controller->editorGestures());ParameterChanges changes;int32 queueIndex=0,pointIndex=0;auto* queue=changes.addParameterData(0x202,queueIndex);REQUIRE(queue);REQUIRE(queue->addPoint(0,.75,pointIndex)==kResultOk);
        f.host->data().inputParameterChanges=&changes;f.tick();f.host->data().inputParameterChanges=nullptr;editor.poll();
        auto* slider=dynamic_cast<juce::Slider*>(editor.controlComponent(0x202));REQUIRE(slider && slider->getValue()==-15 && f.handler->events.empty());
    });
    failures+=test::run("Explore navigation closes gestures without changing the patch",[]{
        Connected f;ui::PluginEditor editor(f.service,f.controller->editorGestures());auto before=test::saved(*f.host);
        screenshot(editor,"-empty");
        auto button=[&](const char* id){auto* b=dynamic_cast<juce::Button*>(child(editor,id));REQUIRE(b && b->onClick);return b;};
        REQUIRE(button("explore-screen")->getToggleState());REQUIRE(button("lane-select-2")->getToggleState());
        REQUIRE(editor.beginGesture(0x323));button("lane-select-1")->onClick();
        REQUIRE(f.handler->events.size()==2 && f.handler->events.back().kind=='E');
        REQUIRE(!editor.controlComponent(0x323)->isVisible() || !editor.controlComponent(0x323)->getParentComponent()->isVisible());
        REQUIRE(editor.beginGesture(0x100));button("details-screen")->onClick();
        REQUIRE(f.handler->events.size()==4 && f.handler->events.back().kind=='E');
        REQUIRE(test::saved(*f.host)==before);
        REQUIRE(button("animate-artwork")->getToggleState());button("animate-artwork")->onClick();
        REQUIRE(!button("animate-artwork")->getToggleState());REQUIRE(test::saved(*f.host)==before);
    });
    failures+=test::run("rotary amounts use percentage entry without changing physical values",[]{
        Connected f;ui::PluginEditor editor(f.service,f.controller->editorGestures());
        auto* amount=dynamic_cast<juce::Slider*>(editor.controlComponent(0x324));REQUIRE(amount);
        REQUIRE(amount->getSliderStyle()==juce::Slider::RotaryVerticalDrag);
        REQUIRE(amount->getTextFromValue(.375).contains("37.5"));
        REQUIRE(std::abs(amount->getValueFromText("37.5 %")-.375)<1e-9);
        amount->setValue(amount->getValueFromText("37.5 %"),juce::sendNotificationSync);
        REQUIRE(test::saved(*f.host).controls.values[*plugin::parameterIndex(0x324)]==.375);
        auto* pitch=dynamic_cast<juce::Slider*>(editor.controlComponent(0x325));REQUIRE(pitch);
        REQUIRE(pitch->getValueFromText("-7.25 st")==-7.25);
        for(int i=0;i<pitch->getNumChildComponents();++i)if(auto* value=dynamic_cast<juce::Label*>(pitch->getChildComponent(i)))REQUIRE(value->getText()==pitch->getTextFromValue(pitch->getValue()));
        REQUIRE(f.handler->events.size()==3);
    });
    failures+=test::run("Shift drag adjusts rotary controls at one tenth sensitivity",[]{
        Connected f;ui::PluginEditor editor(f.service,f.controller->editorGestures());
        auto* rate=dynamic_cast<juce::Slider*>(editor.controlComponent(0x100));REQUIRE(rate);
        auto drag=[&](int flags){juce::Point<float> down{float(rate->getWidth())/2,30},to=down.translated(0,-24);
            rate->mouseDown(mouse(*rate,down,down,false,flags));rate->mouseDrag(mouse(*rate,to,down,true,flags));rate->mouseUp(mouse(*rate,to,down,true,flags));f.tick();return rate->getValue();};
        const auto normal=drag(0);REQUIRE(normal>0);rate->setValue(0,juce::sendNotificationSync);f.tick();f.handler->events.clear();
        const auto fine=drag(juce::ModifierKeys::shiftModifier);REQUIRE(std::abs(fine-normal*.1)<1e-5);
        REQUIRE(f.handler->events.front().kind=='B' && f.handler->events.back().kind=='E');
        auto* pan=dynamic_cast<juce::Slider*>(editor.controlComponent(0x322));REQUIRE(pan && std::abs(pan->getValueFromText("-50 %")+.5)<1e-9);
    });
    failures+=test::run("static artwork restores the same image after lane activity",[]{
        ui::GeometryView geometry;geometry.setSize(120,120);auto original=geometry.createComponentSnapshot(geometry.getLocalBounds());
        geometry.setActivity({1,.5f,.75f},true);auto active=geometry.createComponentSnapshot(geometry.getLocalBounds());
        geometry.setActivity({1,.5f,.75f},false);auto stopped=geometry.createComponentSnapshot(geometry.getLocalBounds());
        unsigned changed=0;for(int y=0;y<120;++y)for(int x=0;x<120;++x){REQUIRE(original.getPixelAt(x,y)==stopped.getPixelAt(x,y));changed+=original.getPixelAt(x,y)!=active.getPixelAt(x,y);}REQUIRE(changed>100);
    });
    failures+=test::run("Deja Vu artwork reacts independently to each lane and resets when disabled",[]{
        Connected f;
        ui::PluginEditor editor(f.service,f.controller->editorGestures());
        auto* dial=editor.controlComponent(0x105);
        REQUIRE(dial && dial->getName()==juce::String::fromUTF8("Déjà Vu"));
        auto* row=dynamic_cast<ui::ParameterControl*>(dial->getParentComponent());
        REQUIRE(row && row->label.getText()==dial->getName());
        REQUIRE(dial->getY()-row->label.getBottom()>=6);
        auto* art=dynamic_cast<ui::GeometryView*>(child(editor,"memory-artwork"));
        REQUIRE(art && !art->hitTest(art->getWidth()/2,art->getHeight()/2));
        auto capture=[&]{return art->createComponentSnapshot(art->getLocalBounds());};
        const auto idle=capture();
        REQUIRE(idle.getPixelAt(idle.getWidth()/2,idle.getHeight()/2).isTransparent());
        auto differs=[&](const juce::Image& a,const juce::Image& b){
            for(int y=0;y<a.getHeight();++y)for(int x=0;x<a.getWidth();++x)
                if(a.getPixelAt(x,y)!=b.getPixelAt(x,y))return true;
            return false;
        };
        std::array<juce::Image,3> frames;
        for(unsigned i=0;i<3;++i){
            std::array<float,3> activity{};
            activity[i]=.125f;
            art->setActivity(activity,true);
            frames[i]=capture();
            REQUIRE(differs(idle,frames[i]));
            for(unsigned j=0;j<i;++j)REQUIRE(differs(frames[j],frames[i]));
            art->setActivity(activity,false);
            REQUIRE(!differs(idle,capture()));
        }
    });
    failures+=test::run("scrollable controls remain reachable at supported editor sizes",[]{
        Connected f;test::OwnedWave file;auto* source=std::getenv("MARBLS_EDITOR_SOURCE");test::import(f.service,source?source:file.path);f.tick();ui::PluginEditor editor(f.service,f.controller->editorGestures());
        auto* viewport=dynamic_cast<juce::Viewport*>(child(editor,"workspace"));REQUIRE(viewport && viewport->getViewedComponent());
        for(auto size:{juce::Point<int>{640,400},juce::Point<int>{900,760},juce::Point<int>{1000,760},
                       juce::Point<int>{1018,781},juce::Point<int>{1600,1000}}){editor.setSize(size.x,size.y);editor.poll();
            REQUIRE(viewport->getHeight()>=80);std::array<bool,plugin::parameterCount> reached{};
            for(unsigned screen=0;screen<4;++screen){auto* navigation=dynamic_cast<juce::Button*>(child(editor,screen==3?"details-screen":"explore-screen"));REQUIRE(navigation);navigation->onClick();
                if(screen<3){auto* lane=dynamic_cast<juce::Button*>(child(editor,"lane-select-"+juce::String(screen+1)));REQUIRE(lane);lane->onClick();}
                if(screen==0){
                    auto* dial=dynamic_cast<juce::Slider*>(editor.controlComponent(0x105));
                    REQUIRE(dial);
                    const auto area=dial->getLookAndFeel().getSliderLayout(*dial).sliderBounds;
                    REQUIRE(std::min(area.getWidth(),area.getHeight())>=104);
                    for(auto id:{0x106,0x107,0x108}){
                        const int width=editor.controlComponent(id)->getWidth();
                        REQUIRE(width>=104 && width<=136);
                    }
                }
                if(size.x>=900){
                    REQUIRE(!viewport->getVerticalScrollBar().isVisible());
                    REQUIRE(viewport->getViewArea().contains(viewport->getViewedComponent()->getLocalBounds()));
                    REQUIRE(viewport->getViewedComponent()->getWidth()==viewport->getWidth());
                    REQUIRE(viewport->getViewPositionY()==0);
                }else REQUIRE(viewport->getVerticalScrollBar().isVisible());
                for(const auto& p:plugin::parameters()){auto* c=editor.controlComponent(p.id);REQUIRE(c);auto* row=c->getParentComponent();
                    if(!row->isVisible())continue;reached[*plugin::parameterIndex(p.id)]=true;REQUIRE(c->getWidth()>=40 && c->getHeight()>=24);
                    if(viewport->getViewedComponent()->isParentOf(row)){const auto bounds=viewport->getViewedComponent()->getLocalArea(row,row->getLocalBounds());REQUIRE(viewport->getViewedComponent()->getLocalBounds().contains(bounds));
                        viewport->setViewPosition(0,bounds.getY());REQUIRE(viewport->getViewArea().intersects(bounds));const auto position=viewport->getViewPosition();editor.poll();REQUIRE(viewport->getViewPosition()==position);}
                }
                for(const auto& p:plugin::parameters())for(const auto& q:plugin::parameters())if(p.id<q.id){auto* a=editor.controlComponent(p.id)->getParentComponent();auto* b=editor.controlComponent(q.id)->getParentComponent();
                    if(a->isVisible() && b->isVisible() && a->getParentComponent()==b->getParentComponent())REQUIRE(!a->getBounds().intersects(b->getBounds()));}
                const auto suffix="-"+juce::String(size.x)+"-"+juce::String(screen);viewport->setViewPosition(0,0);screenshot(editor,suffix);screenshot(*viewport->getViewedComponent(),suffix+"-canvas");
                if(size.x==640){viewport->setViewPosition(0,viewport->getViewedComponent()->getHeight());screenshot(editor,suffix+"-scrolled");}
                if(size.x==1000 && screen==1)screenshot(editor,suffix+"-retina",2);
            }
            for(auto seen:reached)REQUIRE(seen);
        }
    });
    return failures?1:0;
}
