// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "TestHarness.h"
#include "control/ClockBridge.h"
#include "../reference/ReferenceRun.h"
#include <vector>
namespace marbls::test {
using control::ClockBridge;
using control::ControlDelivery;
using control::HostControlSample;
inline constexpr std::array<std::uint32_t,6> rates{44100,48000,88200,96000,176400,192000};
inline std::uint64_t tickSample(std::uint64_t tick,std::uint32_t rate) {
    return static_cast<std::uint64_t>((static_cast<unsigned __int128>(tick)*rate+31999)/32000);
}
inline reference::Parameters parameters(const control::EngineParameters& source) {
    reference::Parameters p;
#define COPY(field) p.field=source.field
    COPY(clock); COPY(model); COPY(range); COPY(length); COPY(tDeja); COPY(xDeja);
    COPY(rate); COPY(bias); COPY(jitter); COPY(width); COPY(widthRandom); COPY(deja);
    COPY(xRange); COPY(diversity); COPY(scale); COPY(xClock); COPY(spread); COPY(xBias);
    COPY(steps); COPY(external); COPY(yRange); COPY(yDivision); COPY(ySpread); COPY(yBias); COPY(ySteps);
#undef COPY
    return p;
}
inline HostControlSample inputAtHost(std::uint64_t sample,std::uint32_t rate,int model=0) {
    HostControlSample out;
    out.beatsPerSample=2./rate; out.ppq=3.125+double(sample)*out.beatsPerSample;
    auto& p=out.parameters; p.model=model; p.rate=36; p.xClock=2; p.jitter=.25f;
    // Absolute automation points deliberately cut across five-frame calls.
    if(sample>=11) {p.bias=.8f; p.spread=.8f;}
    if(sample>=97) {p.rate=48; p.xBias=.2f;}
    if(sample>=rate/2) {p.tDeja=1;p.xDeja=2;p.deja=1;}
    return out;
}
inline std::vector<ControlDelivery> oracle(std::uint32_t rate,std::uint32_t hostFrames,int model=0) {
    reference::Session engine(reference::production());
    std::vector<ControlDelivery> out; out.reserve(std::uint64_t(hostFrames)*32000/rate);
    std::array<bool,3> prior{}; std::uint64_t ordinal=0;
    auto delay=(5*rate+31999)/32000;
    for(std::uint64_t tick=0;tickSample(tick+4,rate)<hostFrames;tick+=5) {
        reference::Input input;
        for(int i=0;i<5;++i) {
            auto host=tickSample(tick+i,rate); auto h=inputAtHost(host,rate,model);
            auto remainder=((tick+i)*rate)%32000;
            double fraction=remainder?double(remainder)/32000.-1.:0.;
            input.ppq[i]=h.ppq+fraction*h.beatsPerSample;
        }
        auto boundary=inputAtHost(tickSample(tick+4,rate),rate,model);
        auto block=engine.process(parameters(boundary.parameters),input);
        for(int i=0;i<5;++i) {
            ControlDelivery value; value.frame.dueSample=tickSample(tick+i,rate)+delay;
            value.frame.nativeTick=tick+i; value.frame.ordinal=ordinal++;
            for(int ch=0;ch<4;++ch) value.frame.volts[ch]=std::bit_cast<float>(block.volts[i][ch]);
            for(int ch=0;ch<3;++ch) {
                value.frame.gates[ch]=block.gates[i][ch];
                value.rising[ch]=value.frame.gates[ch] && !prior[ch]; prior[ch]=value.frame.gates[ch];
            }
            if(value.frame.dueSample<hostFrames) out.push_back(value);
        }
    }
    return out;
}
inline control::ControlSink collect(std::vector<ControlDelivery>& target) {
    return {&target,[](void* p,const ControlDelivery& value) noexcept {
        static_cast<std::vector<ControlDelivery>*>(p)->push_back(value);
    }};
}
inline std::vector<ControlDelivery> render(ClockBridge& bridge,std::uint32_t rate,
    std::uint32_t frames,std::uint64_t offset=0,int model=0) {
    std::vector<ControlDelivery> out; out.reserve(frames); auto sink=collect(out);
    for(std::uint32_t i=0;i<frames;++i) REQUIRE(bridge.advance(inputAtHost(i+offset,rate,model),sink));
    return out;
}
}
