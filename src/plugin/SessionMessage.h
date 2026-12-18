// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PluginSession.h"
#include "public.sdk/source/vst/vstcomponentbase.h"
#include <array>
namespace marbls::plugin {
inline constexpr char sessionRequest[]="MARBLS.Session.Request.1",sessionReply[]="MARBLS.Session.Reply.1",sessionReady[]="MARBLS.Session.Ready.1";
inline constexpr char serviceTokenKey[]="MARBLS.Service.Token",connectionTokenKey[]="MARBLS.Connection.Token";
using SessionToken=std::array<std::uint8_t,16>;
// Off-audio rendezvous metadata only. Weak references do not own workers, media,
// engines or RNG. Tokens are random capabilities, never addresses or saved state.
class SessionRegistration {
    SessionToken id{};
public:
    explicit SessionRegistration(const std::shared_ptr<PluginSession>&);
    ~SessionRegistration();
    SessionRegistration(const SessionRegistration&)=delete;
    SessionRegistration& operator=(const SessionRegistration&)=delete;
    const SessionToken& token() const noexcept{return id;}
    void remove();
};
SessionToken newSessionToken();
bool readSessionToken(Steinberg::Vst::IMessage*,const char*,SessionToken&);
std::shared_ptr<PluginSession> resolveSession(const SessionToken&);
Steinberg::tresult requestSession(Steinberg::Vst::ComponentBase&,const SessionToken&);
Steinberg::tresult sendSession(Steinberg::Vst::ComponentBase&,const SessionToken&,const SessionToken&);
}
