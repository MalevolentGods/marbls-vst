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
    // A zeroed weak reference after selection must never restart discovery.
    __block bool selected=candidate!=nil;
    __block __weak NSWindow* document=candidate;
    __block NSURL* pendingURL=nil;
    __block int remaining=50;
    auto timer=CFRunLoopTimerCreateWithHandler(nullptr,CFAbsoluteTimeGetCurrent()+.05,.1,0,0,
        ^(CFRunLoopTimerRef timer){
            auto owner=session.lock();
            if(!owner){CFRunLoopTimerInvalidate(timer);return;}
            --remaining;
            NSWindow* window=document;
            if(!selected){
                for(NSWindow* visible in NSApp.windows){
                    if(!visible.visible || !visible.canBecomeMainWindow)continue;
                    if(window){CFRunLoopTimerInvalidate(timer);return;}
                    window=visible;
                }
                if(window){document=window;selected=true;}
            }
            if(selected && (!window.visible || !window.canBecomeMainWindow)){
                CFRunLoopTimerInvalidate(timer);return;
            }
            NSURL* url=window.representedURL;
            if(pendingURL && ![pendingURL isEqual:url]){
                CFRunLoopTimerInvalidate(timer);return;
            }
            if(!url && remaining>0)return;
            if(url.isFileURL && [url.pathExtension.lowercaseString isEqualToString:@"als"] &&
               (!url.host.length || [url.host isEqualToString:@"localhost"])){
                NSURL* folder=url.URLByDeletingLastPathComponent;
                const char* root=folder.fileSystemRepresentation;
                if(root && owner->recoverProject(request,root)==PluginSession::ProjectRecovery::Busy && remaining>0){
                    pendingURL=url;
                    return;
                }
            }
            CFRunLoopTimerInvalidate(timer);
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
