// SPDX-License-Identifier: AGPL-3.0-only
#include "platform/Random.h"
#include "SessionMessage.h"
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <stdexcept>
namespace marbls::plugin {
namespace {
struct Rendezvous {std::mutex mutex;std::map<SessionToken,std::weak_ptr<PluginSession>> entries;};
Rendezvous& rendezvous(){static Rendezvous value;return value;}
}
SessionToken newSessionToken(){SessionToken value{};do{platform::randomBytes(value.data(),value.size());}while(value==SessionToken{});return value;}
SessionRegistration::SessionRegistration(const std::shared_ptr<PluginSession>& service){
    if(!service)throw std::invalid_argument("missing instance service");
    auto& table=rendezvous();std::lock_guard lock(table.mutex);
    for(unsigned attempt=0;attempt<64;++attempt){auto candidate=newSessionToken();if(table.entries.emplace(candidate,service).second){id=candidate;return;}}
    throw std::runtime_error("instance token collision");
}
SessionRegistration::~SessionRegistration(){remove();}
void SessionRegistration::remove(){if(id==SessionToken{})return;auto& table=rendezvous();std::lock_guard lock(table.mutex);table.entries.erase(id);id={};}
std::shared_ptr<PluginSession> resolveSession(const SessionToken& token){
    auto& table=rendezvous();std::lock_guard lock(table.mutex);auto found=table.entries.find(token);
    return found==table.entries.end()?nullptr:found->second.lock();
}
bool readSessionToken(Steinberg::Vst::IMessage* message,const char* key,SessionToken& value){
    const void* data=nullptr;Steinberg::uint32 bytes=0;
    if(!message || !message->getAttributes() || message->getAttributes()->getBinary(key,data,bytes)!=Steinberg::kResultOk || !data || bytes!=value.size())return false;
    std::memcpy(value.data(),data,value.size());return value!=SessionToken{};
}
Steinberg::tresult requestSession(Steinberg::Vst::ComponentBase& sender,const SessionToken& connection){
    auto message=Steinberg::owned(sender.allocateMessage());if(!message || !message->getAttributes())return Steinberg::kResultFalse;
    message->setMessageID(sessionRequest);
    if(message->getAttributes()->setBinary(connectionTokenKey,connection.data(),connection.size())!=Steinberg::kResultOk)return Steinberg::kResultFalse;
    return sender.sendMessage(message);
}
Steinberg::tresult sendSession(Steinberg::Vst::ComponentBase& sender,const SessionToken& service,const SessionToken& connection){
    if(service==SessionToken{})return Steinberg::kResultFalse;
    auto message=Steinberg::owned(sender.allocateMessage());if(!message || !message->getAttributes())return Steinberg::kResultFalse;
    message->setMessageID(sessionReply);
    if(message->getAttributes()->setBinary(serviceTokenKey,service.data(),service.size())!=Steinberg::kResultOk ||
       message->getAttributes()->setBinary(connectionTokenKey,connection.data(),connection.size())!=Steinberg::kResultOk)return Steinberg::kResultFalse;
    return sender.sendMessage(message);
}
}
