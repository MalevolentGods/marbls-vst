// SPDX-License-Identifier: AGPL-3.0-only
#include <windows.h>
#include "PluginView.h"
#include "PluginEditor.h"
#include "public.sdk/source/common/pluginview.h"
#include <cstring>
namespace marbls::ui {
using namespace Steinberg;
class PluginView final : public CPluginView {
    std::shared_ptr<plugin::PluginSession> service;
    bool onUiThread() const {
        return !systemWindow || GetWindowThreadProcessId(static_cast<HWND>(systemWindow),nullptr)==GetCurrentThreadId();
    }
    void resizeEditor() {
        auto scale=editor->getPeer()->getPlatformScaleFactor();
        editor->setSize(juce::roundToInt(rect.getWidth()/scale),juce::roundToInt(rect.getHeight()/scale));
    }
    EditorGestures gestures;
    std::unique_ptr<juce::ScopedJuceInitialiser_GUI> gui;
    std::unique_ptr<PluginEditor> editor;
public:
    explicit PluginView(std::shared_ptr<plugin::PluginSession> s,EditorGestures g):service(std::move(s)),gestures(std::move(g)){rect={0,0,1000,760};}
    ~PluginView() override{detach();}
    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override{return type && std::strcmp(type,kPlatformTypeHWND)==0?kResultTrue:kResultFalse;}
    tresult PLUGIN_API attached(void* parent,FIDString type) override{try{
        if(!parent || isAttached() || isPlatformTypeSupported(type)!=kResultTrue)return kInvalidArgument;
        if(!IsWindow(static_cast<HWND>(parent)) || GetWindowThreadProcessId(static_cast<HWND>(parent),nullptr)!=GetCurrentThreadId())return kInvalidArgument;
        gui=std::make_unique<juce::ScopedJuceInitialiser_GUI>();editor=std::make_unique<PluginEditor>(service,gestures);
        editor->addToDesktop(0,parent);
        if(!editor->getPeer()){detach();return kResultFalse;}
        resizeEditor();editor->setVisible(true);systemWindow=parent;return kResultOk;
    }catch(...){detach();return kResultFalse;}}
    void detach(){if(editor){editor->setVisible(false);editor->removeFromDesktop();editor.reset();}systemWindow=nullptr;gui.reset();}
    tresult PLUGIN_API removed() override{if(!onUiThread())return kResultFalse;detach();return kResultOk;}
    tresult PLUGIN_API canResize() override{return kResultTrue;}
    tresult PLUGIN_API checkSizeConstraint(ViewRect* value) override{
        if(!value)return kInvalidArgument;value->right=value->left+std::clamp(value->getWidth(),640,1600);value->bottom=value->top+std::clamp(value->getHeight(),400,1000);return kResultOk;
    }
    tresult PLUGIN_API onSize(ViewRect* value) override{
        if(!onUiThread() || !value || value->getWidth()<640 || value->getWidth()>1600 || value->getHeight()<400 || value->getHeight()>1000)return kInvalidArgument;
        rect=*value;if(editor)resizeEditor();return kResultOk;
    }
};
IPlugView* makePluginView(std::shared_ptr<plugin::PluginSession> service,EditorGestures gestures){return service?new PluginView(std::move(service),std::move(gestures)):nullptr;}
}
