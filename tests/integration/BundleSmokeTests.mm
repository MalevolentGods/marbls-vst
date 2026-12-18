// SPDX-License-Identifier: AGPL-3.0-only
#import <Cocoa/Cocoa.h>
#include "TestHarness.h"
#include "Vst3Harness.h"
#include "plugin/PluginIds.h"
#include "plugin/Parameters.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/connectionproxy.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/gui/iplugview.h"
using namespace Steinberg;using namespace Steinberg::Vst;
int main(int argc,char** argv){if(argc!=2)return 2;@autoreleasepool {
    [NSApplication sharedApplication];
    return marbls::test::run("load signed local bundle, actual factory, proxies, silent processor and Cocoa views",[&]{
        std::string error;auto module=VST3::Hosting::Module::create(argv[1],error);if(!module)throw std::runtime_error(error);
        auto& factory=*module->getFactory().get();REQUIRE(factory.countClasses()==2);
        PFactoryInfo publisher{};
        REQUIRE(factory.getFactoryInfo(&publisher)==kResultOk);
        REQUIRE(std::string_view(publisher.vendor)=="Malevolent Gods");
        PClassInfo processor{},controllerInfo{};
        REQUIRE(factory.getClassInfo(0,&processor)==kResultOk);
        REQUIRE(factory.getClassInfo(1,&controllerInfo)==kResultOk);
        REQUIRE(std::string_view(processor.name)=="MARBLS");
        REQUIRE(std::string_view(controllerInfo.name)=="MARBLS Controller");
        for(unsigned i=0;i<3;++i){auto words=marbls::plugin::processorUid;FUID uid(words[0],words[1],words[2],words[3]);
            marbls::test::Vst3Harness host(factory,uid);host.prepare(48000,128,kSample32);REQUIRE(host.process(128)==kResultOk);
            for(unsigned frame=0;frame<128;++frame)REQUIRE(host.sample32(0,frame)==0 && host.sample32(1,frame)==0);
            TUID controllerId{};REQUIRE(host.component().getControllerClassId(controllerId)==kResultOk);
            IEditController* rawController=nullptr;REQUIRE(factory.createInstance(controllerId,IEditController::iid,reinterpret_cast<void**>(&rawController))==kResultOk);auto controller=owned(rawController);
            HostApplication app;REQUIRE(controller->initialize(&app)==kResultOk && controller->getParameterCount()==marbls::plugin::parameterCount);
            IConnectionPoint *a=nullptr,*b=nullptr;REQUIRE(host.component().queryInterface(IConnectionPoint::iid,reinterpret_cast<void**>(&a))==kResultOk);
            REQUIRE(controller->queryInterface(IConnectionPoint::iid,reinterpret_cast<void**>(&b))==kResultOk);auto processorConnection=owned(a),controllerConnection=owned(b);
            auto processorProxy=owned(new ConnectionProxy(processorConnection)),controllerProxy=owned(new ConnectionProxy(controllerConnection));
            REQUIRE(processorProxy->connect(controllerConnection)==kResultOk && controllerProxy->connect(processorConnection)==kResultOk);
            auto view=owned(controller->createView(ViewType::kEditor));REQUIRE(view);
            NSWindow* window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,900,520) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
            REQUIRE(view->attached((__bridge void*)window.contentView,kPlatformTypeNSView)==kResultOk && window.contentView.subviews.count==1);
            REQUIRE(view->removed()==kResultOk && window.contentView.subviews.count==0);view=nullptr;
            REQUIRE(controllerProxy->disconnect() && processorProxy->disconnect());REQUIRE(controller->terminate()==kResultOk);
        }
    });
}}
