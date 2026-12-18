// SPDX-License-Identifier: AGPL-3.0-only
#import <Cocoa/Cocoa.h>
#include "PluginFixture.h"
#include "plugin/Vst3Controller.h"
#include "ui/PluginEditor.h"
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
int main(){@autoreleasepool {juce::ScopedJuceInitialiser_GUI gui;int failures=0;auto* factory=GetPluginFactory();
    failures+=test::run("real NSView attachment resize removal and reopen",[&]{
        test::Vst3Harness host(*factory,test::processorClass());auto controller=owned(new plugin::Vst3Controller);HostApplication app;REQUIRE(controller->initialize(&app)==kResultOk);
        IConnectionPoint* raw=nullptr;REQUIRE(host.component().queryInterface(IConnectionPoint::iid,reinterpret_cast<void**>(&raw))==kResultOk);auto connection=owned(raw);
        REQUIRE(connection->connect(controller)==kResultOk && controller->connect(connection)==kResultOk);
        NSWindow* window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,1000,650) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        for(unsigned repeat=0;repeat<5;++repeat){auto view=owned(controller->createView(ViewType::kEditor));REQUIRE(view);
            REQUIRE(view->attached(nullptr,kPlatformTypeNSView)!=kResultOk);
            REQUIRE(view->attached((__bridge void*)window.contentView,"HWND")!=kResultOk);
            REQUIRE(view->attached((__bridge void*)window.contentView,kPlatformTypeNSView)==kResultOk);
            REQUIRE(window.contentView.subviews.count==1);auto* child=window.contentView.subviews[0];
            ViewRect size(0,0,1000,650);REQUIRE(view->onSize(&size)==kResultOk);REQUIRE(child.frame.size.width==1000 && child.frame.size.height==650);
            ViewRect tooSmall(0,0,10,10);REQUIRE(view->checkSizeConstraint(&tooSmall)==kResultOk && tooSmall.getWidth()>=640 && tooSmall.getHeight()>=400);
            REQUIRE(view->removed()==kResultOk && window.contentView.subviews.count==0);
        }
        REQUIRE(controller->disconnect(connection)==kResultOk && connection->disconnect(controller)==kResultOk && controller->terminate()==kResultOk);
    });
    failures+=test::run("visible import cancel and Panic buttons route actions",[]{
        test::OwnedWave file;auto service=std::make_shared<plugin::PluginSession>();ui::PluginEditor editor(service);
        auto* import=dynamic_cast<juce::TextButton*>(editor.findChildWithID("import"));
        auto* cancel=dynamic_cast<juce::TextButton*>(editor.findChildWithID("cancel"));
        auto* panic=dynamic_cast<juce::TextButton*>(editor.findChildWithID("panic"));
        REQUIRE(import && cancel && panic && import->isVisible() && cancel->isVisible() && panic->isVisible());
        REQUIRE(import->onClick && cancel->onClick && panic->onClick);panic->onClick();REQUIRE(editor.statusText().containsIgnoreCase("panic"));
        auto* displaySource=std::getenv("MARBLS_EDITOR_SOURCE");test::import(service,displaySource?displaySource:file.path);editor.poll();
        if(auto* selected=std::getenv("MARBLS_EDITOR_TAB"))if(auto* tabs=dynamic_cast<juce::TabbedComponent*>(editor.findChildWithID("exploration-tabs")))tabs->setCurrentTabIndex(std::atoi(selected));
        auto snapshot=editor.createComponentSnapshot(editor.getLocalBounds());REQUIRE(snapshot.isValid());
        if(auto* path=std::getenv("MARBLS_EDITOR_PREVIEW")){juce::File output(path);auto stream=output.createOutputStream();REQUIRE(stream && stream->setPosition(0) && stream->truncate().wasOk());juce::PNGImageFormat png;REQUIRE(png.writeImageToStream(snapshot,*stream));}
    });
    failures+=test::run("actual main-loop timer polls near 30 Hz",[]{
        auto service=std::make_shared<plugin::PluginSession>();ui::PluginEditor editor(service);auto start=editor.pollCount();auto until=std::chrono::steady_clock::now()+std::chrono::milliseconds(650);
        while(std::chrono::steady_clock::now()<until)[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.005]];
        auto polls=editor.pollCount()-start;std::cout<<"timer polls in 650 ms: "<<polls<<'\n';REQUIRE(polls>=12 && polls<=22);
    });
    factory->release();return failures?1:0;
}}
