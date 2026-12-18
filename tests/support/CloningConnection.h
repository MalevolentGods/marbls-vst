// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "public.sdk/source/vst/vstcomponentbase.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include <deque>
#include <cstring>
namespace marbls::test {
// A host may copy message attributes and retain no plug-in-defined interfaces.
// It may also deliver the copy after connect() has returned.
class CloningConnection final : public Steinberg::FObject,public Steinberg::Vst::IConnectionPoint {
    Steinberg::IPtr<Steinberg::Vst::IConnectionPoint> source,destination;
    std::deque<Steinberg::IPtr<Steinberg::Vst::IMessage>> pending;
public:
    bool deferred{};
    Steinberg::IPtr<Steinberg::Vst::IMessage> lastReply;
    explicit CloningConnection(Steinberg::Vst::IConnectionPoint* value):source(value){}
    Steinberg::tresult PLUGIN_API connect(Steinberg::Vst::IConnectionPoint* other) override {
        if(!other || destination)return Steinberg::kResultFalse;
        destination=other;auto result=source->connect(this);if(result!=Steinberg::kResultOk)destination=nullptr;return result;
    }
    Steinberg::tresult PLUGIN_API disconnect(Steinberg::Vst::IConnectionPoint* other) override {
        if(other!=destination || !destination)return Steinberg::kResultFalse;
        auto result=source->disconnect(this);destination=nullptr;return result;
    }
    bool disconnect(){return disconnect(destination)==Steinberg::kResultOk;}
    Steinberg::tresult PLUGIN_API notify(Steinberg::Vst::IMessage* message) override {
        if(!destination || !message)return Steinberg::kResultFalse;
        auto copy=Steinberg::owned<Steinberg::Vst::IMessage>(new Steinberg::Vst::HostMessage);
        copy->setMessageID(message->getMessageID());
        for(auto key:{"MARBLS.Service.Token","MARBLS.Connection.Token"}){
            const void* data=nullptr;Steinberg::uint32 bytes=0;
            if(message->getAttributes()->getBinary(key,data,bytes)==Steinberg::kResultOk)
                copy->getAttributes()->setBinary(key,data,bytes);
        }
        if(std::strcmp(copy->getMessageID(),"MARBLS.Session.Reply.1")==0)lastReply=copy;
        if(deferred){pending.push_back(copy);return Steinberg::kResultOk;}
        return destination->notify(copy);
    }
    bool pump(){if(pending.empty())return false;auto message=pending.front();pending.pop_front();if(destination)destination->notify(message);return true;}
    DEFINE_INTERFACES
        DEF_INTERFACE(Steinberg::Vst::IConnectionPoint)
    END_DEFINE_INTERFACES(Steinberg::FObject)
    REFCOUNT_METHODS(Steinberg::FObject)
};
}
