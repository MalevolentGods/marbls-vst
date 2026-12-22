// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginFixture.h"
#include "StateFixture.h"
#include "plugin/LiveProject.h"
#include "plugin/Vst3Processor.h"
#import <AppKit/AppKit.h>
#include <atomic>
#include <semaphore>

using namespace marbls;
using namespace Steinberg;
namespace {
NSWindow* document(){
    auto window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,100,100)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    window.releasedWhenClosed=NO;
    // Polling must observe the requested visibility even during AppKit transitions.
    window.animationBehavior=NSWindowAnimationBehaviorNone;
    window.alphaValue=0;
    [window orderFront:nil];
    return window;
}

// Advance one real main-loop poll without sleeping for the timer interval.
bool poll(const std::shared_ptr<void>& token){
    auto timer=static_cast<CFRunLoopTimerRef>(token.get());
    REQUIRE(timer && CFRunLoopTimerIsValid(timer));
    CFRunLoopTimerSetNextFireDate(timer,CFAbsoluteTimeGetCurrent());
    // A busy main loop can spend the entire first slice handling window events.
    const auto due=CFRunLoopTimerGetNextFireDate(timer);
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    while(CFRunLoopTimerIsValid(timer) && CFRunLoopTimerGetNextFireDate(timer)<=due){
        REQUIRE(std::chrono::steady_clock::now()<deadline);
        CFRunLoopRunInMode(kCFRunLoopDefaultMode,.01,false);
    }
    return CFRunLoopTimerIsValid(timer);
}

struct AdmissionGate {
    std::binary_semaphore entered{0},resume{0};
    std::atomic<bool> armed=false;
    sample::ImportOptions options(){
        sample::ImportOptions options;
        options.hooks.context=this;
        options.hooks.allowAllocation=[](void* context,sample::ImportAllocation kind,std::uint64_t) noexcept {
            auto& gate=*static_cast<AdmissionGate*>(context);
            if(kind!=sample::ImportAllocation::Request || !gate.armed)return true;
            gate.entered.release();
            gate.resume.try_acquire_for(std::chrono::seconds(3));
            return false; // Leave the original restore current.
        };
        return options;
    }
};
}

int liveProjectTests(const state::PatchState& patch,const std::filesystem::path& moved){
    @autoreleasepool {
        AdmissionGate gate;
        auto processor=owned(new plugin::Vst3Processor(gate.options()));
        test::Vst3Harness host(processor);
        auto service=test::session(host.component());
        auto bytes=test::encoded(patch);
        MemoryStream input(bytes.data(),bytes.size());
        REQUIRE(host.component().setState(&input)==kResultOk);
        const auto request=service->importStatus().request;
        NSURL* url=[NSURL fileURLWithPath:@((moved/"Set.als").c_str())];
        int failures=test::run("cold launch stops after 50 polls",[&]{
            auto timer=plugin::awaitLiveProject(service,request);
            for(int i=1;i<50;++i)REQUIRE(poll(timer));
            REQUIRE(!poll(timer));
        });
        failures+=test::run("cold launch never follows a replacement window",[&]{
            auto timer=plugin::awaitLiveProject(service,request);
            auto original=document();
            REQUIRE(original.visible && original.canBecomeMainWindow);
            REQUIRE(poll(timer));
            [original orderOut:nil];
            REQUIRE(!original.visible);
            [original close];
            auto replacement=document();
            replacement.representedURL=url;
            bool active=poll(timer);
            [replacement close];
            REQUIRE(!active);
            REQUIRE(service->importStatus().request==request);
        });
        auto contend=[&](const std::shared_ptr<void>& timer){
            gate.armed=true;
            std::jthread busy([&]{service->requestImport("/unused.wav");});
            REQUIRE(gate.entered.try_acquire_for(std::chrono::seconds(3)));
            bool active=poll(timer);
            gate.resume.release();
            busy.join();
            gate.armed=false;
            REQUIRE(active);
            REQUIRE(service->importStatus().request==request);
        };
        failures+=test::run("busy admission cancels when the same window switches Sets",[&]{
            auto window=document();
            auto timer=plugin::awaitLiveProject(service,request);
            window.representedURL=url;
            contend(timer);
            window.representedURL=[url.URLByDeletingLastPathComponent URLByAppendingPathComponent:@"Other.als"];
            REQUIRE(!poll(timer));
            [window close];
            REQUIRE(service->importStatus().request==request);
        });
        failures+=test::run("busy admission retries the same missing restore",[&]{
            auto window=document();
            auto timer=plugin::awaitLiveProject(service,request);
            window.representedURL=url;
            contend(timer);
            REQUIRE(!poll(timer));
            [window close];
            REQUIRE(service->importStatus().request!=request);
        });
        return failures;
    }
}
