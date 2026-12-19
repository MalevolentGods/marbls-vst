// SPDX-License-Identifier: AGPL-3.0-only
// Timing adapted from Cobbles Sequencer (Copyright 2026 Cobbles contributors).
#include "ClockBridge.h"
#include <cmath>
#include <limits>
namespace marbls::control {
namespace {
using Wide=unsigned __int128;
constexpr std::uint64_t maximum=std::numeric_limits<std::uint64_t>::max();
bool supported(std::uint32_t r) noexcept { return r==44100||r==48000||r==88200||r==96000||r==176400||r==192000; }
// Keep wide products and comparisons. Splitting before division avoids a
// compiler-runtime dependency on __udivti3 under the Microsoft ABI.
Wide scaleTime(std::uint64_t input,std::uint32_t mul,std::uint32_t div,std::uint32_t bias) noexcept {
    return Wide(input/div)*mul + ((input%div)*mul+bias)/div;
}
Wide hostAt(std::uint64_t tick,std::uint32_t rate) noexcept { return scaleTime(tick,rate,32000,31999); }
bool validClock(const state::ClockBridgeState& c) noexcept {
    if(!std::isfinite(c.hostRate) || c.hostRate<44100 || c.hostRate>192000) return false;
    auto rate=static_cast<std::uint32_t>(c.hostRate);
    if(rate!=c.hostRate || !supported(rate) || c.latency!=(5*rate+31999)/32000 ||
       c.partialCount>=5 || c.delayHead>=32 || c.delayCount>32 ||
       c.partialCount!=c.nativeTick%5 || c.nextOrdinal!=c.nativeTick-c.partialCount ||
       c.delayCount>c.nextOrdinal || !std::isfinite(c.tempo) || c.tempo<=0 || !std::isfinite(c.lastPpq)) return false;
    auto expected=c.hostSample ? scaleTime(c.hostSample-1,32000,rate,0)+1 : 0;
    if(c.nativeTick!=expected || c.hostSample>maximum-c.latency-1) return false;
    for(auto x:c.ppq) if(!std::isfinite(x)) return false;
    for(unsigned i=0;i<5;++i) if((c.t[i]!=0 && c.t[i]!=3 && c.t[i]!=4) || c.x[i]!=c.t[i]) return false;
    for(auto x:c.automationEndpoints) if(!std::isfinite(x)) return false;
    for(unsigned i=0;i<c.delayCount;++i) {
        const auto& f=c.delayed[(c.delayHead+i)%32];
        if(f.nativeTick!=c.nextOrdinal-c.delayCount+i || f.ordinal!=f.nativeTick ||
           Wide(f.dueSample)!=hostAt(f.nativeTick,rate)+c.latency || f.dueSample<c.hostSample) return false;
        for(auto x:f.volts) if(!std::isfinite(x)) return false;
    }
    // Every undelivered completed tick must be represented, not just a suffix.
    if(c.nextOrdinal>c.delayCount && hostAt(c.nextOrdinal-c.delayCount-1,rate)+c.latency>=c.hostSample) return false;
    if(!c.contextValid && (c.nativeTick||c.hostSample||c.partialCount||c.delayCount)) return false;
    return true;
}
bool prepareSavedClock(state::ClockBridgeState& clock) noexcept {
    // A patch saved before setupProcessing has an empty, unprepared bridge.
    // Its zero latency is a sentinel, never permission to accept a running
    // clock with inconsistent timing. Normalize only this empty initial case.
    if(!clock.latency && !clock.contextValid && !clock.hostSample && !clock.nativeTick &&
       !clock.partialCount && !clock.delayCount && std::isfinite(clock.hostRate) && clock.hostRate>=44100 && clock.hostRate<=192000)
        clock.latency=(5*static_cast<std::uint32_t>(clock.hostRate)+31999)/32000;
    return validClock(clock);
}

}
bool ClockBridge::prepare(std::uint32_t rate,std::uint32_t seed) noexcept {
    if(!supported(rate)) return false;
    engine_.init(seed); engine_.captureRuntime(initial_);
    clock_={};clock_.hostRate=rate;clock_.latency=(5*rate+31999)/32000;
    midiHead_=midiCount_=midiClocked_=0;midiLateness_=0;
    prepared_=true;faulted_=false;return true;
}
bool ClockBridge::reconfigure(std::uint32_t rate) noexcept {
    if(!prepared_ || !supported(rate))return false;
    clock_.hostRate=rate;clock_.latency=(5*rate+31999)/32000;
    clearTiming();midiLateness_=0;faulted_=false;return true;
}
void ClockBridge::clearTiming() noexcept {
    auto rate=clock_.hostRate;auto delay=clock_.latency;auto endpoints=clock_.automationEndpoints;
    clock_={};clock_.hostRate=rate;clock_.latency=delay;clock_.automationEndpoints=endpoints;
    midiHead_=midiCount_=midiClocked_=0;
}
bool ClockBridge::setRestart(const RuntimeEngineState& value) noexcept{if(!prepared_ || !value.ready())return false;initial_=value;return true;}
bool ClockBridge::resetWorking(const RuntimeEngineState& value) noexcept{
    if(!prepared_ || !engine_.applyRuntime(value))return false;clearTiming();faulted_=false;return true;
}
void ClockBridge::start(bool repeatable) noexcept {
    if(!prepared_) return;
    if(repeatable && !engine_.applyRuntime(initial_)) {faulted_=true;stop();return;}
    engine_.invalidateHostPhase();clearTiming();clock_.contextValid=true;faulted_=false;
}
void ClockBridge::stop() noexcept { clearTiming(); }
bool ClockBridge::enqueueMidi(std::uint8_t mask,const std::array<float,3>& velocity) noexcept {
    if(!prepared_ || !clock_.contextValid || faulted_ || !mask || mask>7 || midiCount_==midiCapacity)return false;
    for(unsigned lane=0;lane<3;++lane)if((mask&(1u<<lane)) &&
        (!std::isfinite(velocity[lane]) || velocity[lane]<=0 || velocity[lane]>1))return false;
    const auto rate=static_cast<std::uint32_t>(clock_.hostRate);
    auto tick=scaleTime(clock_.hostSample,32000,rate,rate-1);
    if(midiCount_)tick=std::max(tick,Wide(midi_[(midiHead_+midiCount_-1)%midiCapacity].tick)+1);
    // Reserve arithmetic headroom for the fixed bridge delay too.
    if(tick>maximum || hostAt(static_cast<std::uint64_t>(tick),rate)>maximum-clock_.latency)return false;
    auto& group=midi_[(midiHead_+midiCount_)%midiCapacity];group={static_cast<std::uint64_t>(tick),mask,velocity};++midiCount_;
    midiLateness_=std::max(midiLateness_,static_cast<std::uint64_t>(hostAt(group.tick,rate))-clock_.hostSample);
    return true;
}
bool ClockBridge::advance(const HostControlSample& sample,ControlSink sink) noexcept {
    if(faulted_) return false;
    if(!clock_.contextValid) return true;
    if(!std::isfinite(sample.ppq) || !std::isfinite(sample.beatsPerSample) || sample.beatsPerSample<=0 ||
       clock_.hostSample>maximum-clock_.latency-1) {faulted_=true;stop();return false;}
    const auto rate=static_cast<std::uint32_t>(clock_.hostRate);
    const auto tempo=sample.beatsPerSample*rate*60.;
    if(!std::isfinite(tempo)) {faulted_=true;stop();return false;}
    clock_.lastPpq=sample.ppq;clock_.tempo=tempo;
    // All supported host rates exceed 32 kHz: at most one native tick per sample.
    if(Wide(clock_.hostSample)*32000>=Wide(clock_.nativeTick)*rate) {
        auto remainder=static_cast<std::uint32_t>(((clock_.nativeTick%32000)*rate)%32000);
        double fraction=remainder?double(remainder)/32000.-1.:0.;
        auto fill=clock_.partialCount;
        clock_.ppq[fill]=sample.ppq+fraction*sample.beatsPerSample;
        if(!std::isfinite(clock_.ppq[fill])) {faulted_=true;stop();return false;}
        const bool previous=clock_.nativeTick && (clock_.t[(clock_.nativeTick-1)%5]&1);
        const bool pulse=sample.midi && midiClocked_<midiCount_ &&
            midi_[(midiHead_+midiClocked_)%midiCapacity].tick==clock_.nativeTick;
        clock_.t[fill]=clock_.x[fill]=sample.midi?(pulse?3:(previous?4:0)):0;
        if(pulse)++midiClocked_;
        ++clock_.nativeTick;
        if(++clock_.partialCount==5) {
            if(clock_.delayCount+5>clock_.delayed.size()) {faulted_=true;stop();return false;}
            EngineInput input;
            for(unsigned i=0;i<5;++i) {input.ppq[i]=clock_.ppq[i];input.t[i]=clock_.t[i];input.x[i]=clock_.x[i];}
            auto parameters=sample.parameters;if(sample.midi){parameters.clock=2;parameters.xClock=4;}
            EngineOutput result;engine_.process(parameters,input,result);
            for(unsigned i=0;i<5;++i) {
                auto& frame=clock_.delayed[(clock_.delayHead+clock_.delayCount)%32];
                frame.nativeTick=clock_.nativeTick-5+i;
                frame.dueSample=static_cast<std::uint64_t>(hostAt(frame.nativeTick,rate))+clock_.latency;
                frame.ordinal=clock_.nextOrdinal++;
                std::copy(std::begin(result.volts[i]),std::end(result.volts[i]),frame.volts.begin());
                std::copy(std::begin(result.gates[i]),std::end(result.gates[i]),frame.gates.begin());
                ++clock_.delayCount;
            }
            clock_.partialCount=0;
        }
    }
    if(clock_.delayCount && clock_.delayed[clock_.delayHead].dueSample<=clock_.hostSample) {
        ControlDelivery value{clock_.delayed[clock_.delayHead]};
        if(midiClocked_ && midi_[midiHead_].tick==value.frame.nativeTick){
            const auto& group=midi_[midiHead_];value.midiMask=group.mask;value.velocity=group.velocity;
            midiHead_=(midiHead_+1)%midiCapacity;--midiCount_;--midiClocked_;
        }
        for(unsigned i=0;i<3;++i) {
            value.rising[i]=value.frame.gates[i] && !clock_.previousGates[i];
            clock_.previousGates[i]=value.frame.gates[i];
        }
        clock_.delayHead=(clock_.delayHead+1)%32;--clock_.delayCount;
        if(sink.deliver) sink.deliver(sink.context,value);
    }
    ++clock_.hostSample;return true;
}
bool ClockBridge::process(std::span<const HostControlSample> samples,ControlSink sink) noexcept {
    for(const auto& sample:samples) if(!advance(sample,sink)) return false;
    return !faulted_;
}
void ClockBridge::saveEngine(state::GeneratorArchive& destination) noexcept {
    EngineSnapshot snapshot;engine_.save(snapshot);destination.version=1;destination.size=snapshot.size;
    std::copy_n(snapshot.bytes.begin(),snapshot.size,destination.bytes.begin());
}
void ClockBridge::capture(BridgeContinuation& target) noexcept {
    engine_.captureRuntime(target.engine);target.clock=clock_;
}
bool ClockBridge::validSavedClock(const state::ClockBridgeState& source) noexcept {
    auto clock=source;return prepareSavedClock(clock);
}
bool ClockBridge::resume(const BridgeContinuation& source) noexcept {
    auto clock=source.clock;
    if(!prepared_ || clock.hostRate!=clock_.hostRate || !prepareSavedClock(clock)) return false;
    if(!engine_.applyRuntime(source.engine)) return false;
    clock_=clock;midiHead_=midiCount_=midiClocked_=0;faulted_=false;return true;
}
}
