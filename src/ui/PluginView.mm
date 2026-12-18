// SPDX-License-Identifier: AGPL-3.0-only
#import <Cocoa/Cocoa.h>
#include "PluginView.h"
#include "PluginEditor.h"
#include "public.sdk/source/common/pluginview.h"
#include <cstring>
namespace marbls::ui {
using namespace Steinberg;
class PluginView final : public CPluginView {
    std::shared_ptr<plugin::PluginSession> service;
    EditorGestures gestures;
    std::unique_ptr<juce::ScopedJuceInitialiser_GUI> gui;
    std::unique_ptr<PluginEditor> editor;
public:
    explicit PluginView(std::shared_ptr<plugin::PluginSession> s,EditorGestures g):service(std::move(s)),gestures(std::move(g)){rect={0,0,1000,760};}
    ~PluginView() override{detach();}
    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override{return type && std::strcmp(type,kPlatformTypeNSView)==0?kResultTrue:kResultFalse;}
    tresult PLUGIN_API attached(void* parent,FIDString type) override{try{
        if(![NSThread isMainThread] || !parent || isAttached() || isPlatformTypeSupported(type)!=kResultTrue)return kInvalidArgument;
        if(![(__bridge id)parent isKindOfClass:[NSView class]])return kInvalidArgument;
        gui=std::make_unique<juce::ScopedJuceInitialiser_GUI>();editor=std::make_unique<PluginEditor>(service,gestures);
        editor->setSize(rect.getWidth(),rect.getHeight());editor->addToDesktop(0,parent);editor->setVisible(true);systemWindow=parent;return kResultOk;
    }catch(...){detach();return kResultFalse;}}
    void detach(){if(editor){editor->setVisible(false);editor->removeFromDesktop();editor.reset();}systemWindow=nullptr;gui.reset();}
    tresult PLUGIN_API removed() override{if(![NSThread isMainThread])return kResultFalse;detach();return kResultOk;}
    tresult PLUGIN_API canResize() override{return kResultTrue;}
    tresult PLUGIN_API checkSizeConstraint(ViewRect* value) override{
        if(!value)return kInvalidArgument;value->right=value->left+std::clamp(value->getWidth(),640,1600);value->bottom=value->top+std::clamp(value->getHeight(),400,1000);return kResultOk;
    }
    tresult PLUGIN_API onSize(ViewRect* value) override{
        if(![NSThread isMainThread] || !value || value->getWidth()<640 || value->getWidth()>1600 || value->getHeight()<400 || value->getHeight()>1000)return kInvalidArgument;
        rect=*value;if(editor)editor->setSize(rect.getWidth(),rect.getHeight());return kResultOk;
    }
};
IPlugView* makePluginView(std::shared_ptr<plugin::PluginSession> service,EditorGestures gestures){return service?new PluginView(std::move(service),std::move(gestures)):nullptr;}
}
