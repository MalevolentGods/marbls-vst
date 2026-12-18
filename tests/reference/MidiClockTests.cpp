// SPDX-License-Identifier: AGPL-3.0-only
#include "ReferenceRun.h"
#include "ClockBridgeFixture.h"
#include "RealtimeGuards.h"
using namespace marbls;
int main(){int failures=0;
    for(int model=0;model<7;++model)failures+=test::run("external t/X pulse reference model "+std::to_string(model),[model]{
        reference::Session expected(reference::production()),actual(reference::candidate());reference::Parameters p;p.clock=2;p.xClock=4;p.model=model;
        bool previous=false;
        for(int tick=0;tick<32000;tick+=5){reference::Input input;
            for(int i=0;i<5;++i){const auto at=tick+i;const bool occupied=at<96 || (at>=200 && at<1160) || at%137==0;
                // Every occupied adjacent tick explicitly rises. A following
                // empty tick falls once; it is not an extended high gate.
                input.t[i]=input.x[i]=occupied?3:(previous?4:0);previous=occupied;input.ppq[i]=at/16000.;}
            const auto a=expected.process(p,input),b=actual.process(p,input);reference::finite(b);reference::equal(a,b,model,tick);
        }
    });

    for(auto rate:test::rates)failures+=test::run("MIDI bridge exact reference and startup rate "+std::to_string(rate),[rate]{
        control::ClockBridge bridge;REQUIRE(bridge.prepare(rate,42));bridge.start();
        // Adjacent host timestamps collide at high rates; after stabilization,
        // sparse clocks must retain the same core progression and all X/Y bits.
        const std::array<unsigned,9> timestamps{0,1,2,3,7,13,rate/100,rate/50,rate/25};
        std::vector<std::uint64_t> assigned;
        for(auto stamp:timestamps){const auto ideal=(std::uint64_t(stamp)*32000+rate-1)/rate;
            assigned.push_back(assigned.empty()?ideal:std::max(ideal,assigned.back()+1));}
        std::vector<control::ControlDelivery> actual;actual.reserve(4000);
        const auto frames=rate/10;unsigned next=0;
        for(unsigned frame=0;frame<frames;++frame){
            if(next<timestamps.size() && frame==timestamps[next]){REQUIRE(bridge.enqueueMidi(1u<<(next%3),{.125f,.5f,.875f}));++next;}
            control::HostControlSample h;h.ppq=frame*2./rate;h.beatsPerSample=2./rate;h.midi=true;
            REQUIRE(bridge.advance(h,test::collect(actual)));
        }
        reference::Session expected(reference::production());reference::Parameters p;p.clock=2;p.xClock=4;
        unsigned delivery=0,request=0;bool previous=false;std::array<float,4> initial{};bool laterChanged=false;
        for(std::uint64_t tick=0;test::tickSample(tick+4,rate)<frames;tick+=5){
            reference::Input in;
            for(unsigned i=0;i<5;++i){const auto t=tick+i;const bool pulse=std::find(assigned.begin(),assigned.end(),t)!=assigned.end();
                in.t[i]=in.x[i]=pulse?3:(previous?4:0);previous=pulse;in.ppq[i]=t/16000.;}
            const auto out=expected.process(p,in);
            for(unsigned i=0;i<5 && test::tickSample(tick+i,rate)+bridge.latency()<frames;++i){
                REQUIRE(delivery<actual.size());const auto& got=actual[delivery++];
                REQUIRE(got.frame.nativeTick==tick+i && got.frame.dueSample==test::tickSample(tick+i,rate)+bridge.latency());
                for(unsigned ch=0;ch<4;++ch)REQUIRE(std::bit_cast<std::uint32_t>(got.frame.volts[ch])==out.volts[i][ch]);
                for(unsigned lane=0;lane<3;++lane)REQUIRE(got.frame.gates[lane]==bool(out.gates[i][lane]));
                const bool note=request<assigned.size() && assigned[request]==tick+i;
                REQUIRE(got.midiMask==(note?(1u<<(request%3)):0));
                if(note){REQUIRE(got.velocity==std::array<float,3>{.125f,.5f,.875f});++request;}
                if(tick+i==0)initial=got.frame.volts;
                if(tick+i<70)REQUIRE(got.frame.volts==initial); // Unchanged reference startup stabilization.
                if(tick+i>100)laterChanged|=got.frame.volts!=initial;
            }
        }
        REQUIRE(delivery==actual.size() && request==timestamps.size() && laterChanged && bridge.pendingMidi()==0);
    });
    for(auto rate:test::rates)failures+=test::run("960-clock bound and saturation preserve admitted progression "+std::to_string(rate),[rate]{
        control::ClockBridge bridge;REQUIRE(bridge.prepare(rate,42));bridge.start();
        // The API receives already-grouped timestamps. Fill a stalled clock to
        // exercise the complete capacity and worst-case bound, without rendering.
        for(unsigned i=0;i<960;++i)REQUIRE(bridge.enqueueMidi(2,{0,.75f,0}));
        REQUIRE(bridge.pendingMidi()==960);REQUIRE(!bridge.enqueueMidi(2,{0,1,0}));
        REQUIRE(bridge.maximumMidiLateness()==test::tickSample(959,rate));
        REQUIRE(double(bridge.maximumMidiLateness())/rate<=.030+1./32000);
        std::vector<control::ControlDelivery> frames;frames.reserve(1100);
        for(unsigned sample=0;sample<test::tickSample(1000,rate);++sample){
            control::HostControlSample h;h.ppq=sample*2./rate;h.beatsPerSample=2./rate;h.midi=true;
            REQUIRE(bridge.advance(h,test::collect(frames)));
        }
        reference::Session expected(reference::production());reference::Parameters p;p.clock=2;p.xClock=4;
        unsigned notes=0;
        for(unsigned t=0;t+4<frames.size();t+=5){reference::Input in;
            for(unsigned i=0;i<5;++i){in.t[i]=in.x[i]=t+i<960?3:(t+i==960?4:0);in.ppq[i]=(t+i)/16000.;}
            const auto out=expected.process(p,in);
            for(unsigned i=0;i<5;++i){for(unsigned ch=0;ch<4;++ch)REQUIRE(std::bit_cast<std::uint32_t>(frames[t+i].frame.volts[ch])==out.volts[i][ch]);
                notes+=frames[t+i].midiMask!=0;}
        }
        REQUIRE(notes==960 && bridge.pendingMidi()==0);
        bridge.stop();bridge.start(false);REQUIRE(bridge.pendingMidi()==0);
    });
    failures+=test::run("MIDI partial clock continuation retains core flags but excludes queued notes",[]{
        control::ClockBridge bridge,restored;REQUIRE(bridge.prepare(48000,42) && restored.prepare(48000,42));bridge.start();
        REQUIRE(bridge.enqueueMidi(2,{0,1,0}));control::HostControlSample h;h.beatsPerSample=2./48000;h.midi=true;
        REQUIRE(bridge.advance(h));control::BridgeContinuation continuation;bridge.capture(continuation);
        REQUIRE(control::ClockBridge::validSavedClock(continuation.clock));REQUIRE(restored.resume(continuation));
        REQUIRE(restored.pendingMidi()==0);
        std::vector<control::ControlDelivery> a,b;a.reserve(100);b.reserve(100);
        for(unsigned frame=1;frame<100;++frame){h.ppq=frame*2./48000;REQUIRE(bridge.advance(h,test::collect(a)));REQUIRE(restored.advance(h,test::collect(b)));}
        REQUIRE(a.size()==b.size());for(unsigned i=0;i<a.size();++i){REQUIRE(a[i].frame==b[i].frame);REQUIRE(!b[i].midiMask);}
        REQUIRE(a[0].midiMask==2);
    });
    failures+=test::run("rate reconfiguration clears frame-based MIDI lateness",[]{
        control::ClockBridge bridge;REQUIRE(bridge.prepare(192000,42));bridge.start();
        REQUIRE(bridge.enqueueMidi(2,{0,1,0}) && bridge.enqueueMidi(2,{0,1,0}));
        REQUIRE(bridge.maximumMidiLateness()==6);REQUIRE(bridge.reconfigure(44100));
        REQUIRE(bridge.pendingMidi()==0 && bridge.maximumMidiLateness()==0);
    });
    return failures?1:0;
}
