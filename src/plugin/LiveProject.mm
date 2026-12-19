// SPDX-License-Identifier: AGPL-3.0-only
#include "LiveProject.h"
#include "PluginSession.h"
#import <AppKit/AppKit.h>

namespace marbls::plugin {
// Live assigns its Set URL after setState returns. Follow only the same
// document window, or wait for the first one on a cold launch when
// only the splash screen exists. Never infer a path from a title.
std::shared_ptr<void> awaitLiveProject(std::weak_ptr<PluginSession> session,std::uint64_t request) noexcept {
    if(!NSThread.isMainThread)return {};
    NSWindow* candidate=nil;
    for(NSWindow* window in NSApp.windows){
        if(!window.visible || !window.canBecomeMainWindow)continue;
        if(candidate)return {};
        candidate=window;
    }
    if(candidate.representedURL)return {};
    const bool launching=!candidate;
    __weak NSWindow* document=candidate;
    __block int remaining=50;
    auto timer=CFRunLoopTimerCreateWithHandler(nullptr,CFAbsoluteTimeGetCurrent()+.05,.1,0,0,
        ^(CFRunLoopTimerRef timer){
            NSWindow* window=document;
            if(launching){
                for(NSWindow* visible in NSApp.windows){
                    if(!visible.visible || !visible.canBecomeMainWindow)continue;
                    if(window){CFRunLoopTimerInvalidate(timer);return;}
                    window=visible;
                }
            }
            NSURL* url=window.representedURL;
            if(!url && --remaining>0 && !session.expired())return;
            CFRunLoopTimerInvalidate(timer);
            if(!url.isFileURL || ![url.pathExtension.lowercaseString isEqualToString:@"als"])return;
            if(url.host.length && ![url.host isEqualToString:@"localhost"])return;
            NSURL* folder=url.URLByDeletingLastPathComponent;
            const char* root=folder.fileSystemRepresentation;
            if(root)if(auto owner=session.lock())owner->recoverProject(request,root);
        });
    if(!timer)return {};
    try {
        std::shared_ptr<void> token(timer,[](void* p){
            CFRunLoopTimerInvalidate(static_cast<CFRunLoopTimerRef>(p));CFRelease(p);
        });
        CFRunLoopAddTimer(CFRunLoopGetMain(),timer,kCFRunLoopDefaultMode);
        return token;
    }catch(...){return {};}
}
}
