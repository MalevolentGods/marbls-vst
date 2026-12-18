// SPDX-License-Identifier: AGPL-3.0-only
#include "ClockBridgeFixture.h"
#include "RealtimeGuards.h"
#include "../reference/SequencerReference.h"
using namespace marbls;
using namespace marbls::test;
int main() {
    int failures=0;
    failures+=run("unchanged Cobbles scheduler characterization", [] {
        for(auto rate:rates) {
            auto expected=oracle(rate,rate);
            std::vector<std::pair<int,int>> onsets,actual;
            for(const auto& value:expected) for(int lane=0;lane<3;++lane)
                if(value.rising[lane]) onsets.emplace_back(value.frame.dueSample,lane);
            auto api=reference::productionScheduler(); auto* scheduler=api.create(rate,42);
            for(std::uint32_t i=0;i<rate;++i) {
                auto h=inputAtHost(i,rate);
                api.sample(scheduler,parameters(h.parameters),h.ppq,h.beatsPerSample,int(i),&actual,
                    [](void* p,int sample,int lane) {static_cast<decltype(actual)*>(p)->emplace_back(sample,lane);});
            }
            api.destroy(scheduler); REQUIRE(!onsets.empty()); REQUIRE(actual==onsets);
        }
    });
    for(auto rate:rates) failures+=run("candidate raw output rate "+std::to_string(rate), [rate] {
        for(int model=0;model<7;++model) {
            ClockBridge bridge; REQUIRE(bridge.prepare(rate,42)); bridge.start();
            REQUIRE(bridge.latency()==(5*rate+31999)/32000);
            auto actual=render(bridge,rate,rate,0,model);
            auto expected=oracle(rate,rate,model);
            REQUIRE(!expected.empty()); REQUIRE(actual==expected);
            // Original core retains its two-frame gate alignment.
            REQUIRE(actual[0].frame.gates==std::array<bool,3>{});
            REQUIRE(actual[1].frame.gates==std::array<bool,3>{});
            REQUIRE(actual[0].frame.dueSample==bridge.latency());
            REQUIRE(bridge.clock().nativeTick==32000 && !bridge.faulted());
        }
    });
    failures+=run("fractional PPQ and completion-boundary parameters", [] {
        for(auto rate:rates) {
            ClockBridge bridge; REQUIRE(bridge.prepare(rate,42)); bridge.start();
            for(unsigned i=0;i<37;++i) REQUIRE(bridge.advance(inputAtHost(i,rate)));
            const auto& c=bridge.clock(); REQUIRE(c.nativeTick>5 && c.partialCount==c.nativeTick%5);
            auto first=(c.nativeTick-1)/5*5;
            auto n=c.partialCount?c.partialCount:5;
            if(!c.partialCount) first=c.nativeTick-5;
            for(unsigned i=0;i<n;++i) {
                auto tick=first+i; auto at=tickSample(tick,rate); auto h=inputAtHost(at,rate);
                auto rem=(tick*rate)%32000;
                REQUIRE(c.ppq[i]==h.ppq+(rem?double(rem)/32000.-1.:0.)*h.beatsPerSample);
            }
        }
    });
    failures+=run("raw t triggers differ from X-dependent note gates", [] {
        reference::Session core(reference::production()); reference::Parameters p; p.xClock=2;p.rate=48;
        bool differs=false;
        for(int tick=0;tick<32000;tick+=5) {
            auto result=core.process(p,reference::inputAt(tick));
            for(int i=0;i<5;++i) for(int lane=0;lane<3;++lane) differs|=result.gates[i][lane]!=result.noteGates[i][lane];
        }
        REQUIRE(differs);
        ClockBridge bridge; REQUIRE(bridge.prepare(48000,42)); bridge.start();
        REQUIRE(render(bridge,48000,48000)==oracle(48000,48000));
    });
    for(auto rate:rates) failures+=run("restart stop dropped audio rate "+std::to_string(rate), [rate] {
        {
            ClockBridge bridge; REQUIRE(bridge.prepare(rate,42)); bridge.start();
            auto first=render(bridge,rate,2000); REQUIRE(!first.empty());
            bridge.stop(); auto stopped=bridge.clock();
            REQUIRE(render(bridge,rate,1000,500000).empty()); REQUIRE(bridge.clock()==stopped);
            bridge.start(); REQUIRE(render(bridge,rate,2000)==first);
            ClockBridge dropped; REQUIRE(dropped.prepare(rate,42)); dropped.start();
            for(unsigned i=0;i<2000;++i) REQUIRE(dropped.advance(inputAtHost(i,rate)));
            REQUIRE(render(dropped,rate,2000,2000)==render(bridge,rate,2000,2000));
            bridge.start(false); REQUIRE(bridge.clock().nativeTick==0 && bridge.clock().hostSample==0);
        }
    });
    failures+=run("owned runtime engine copy preserves private RNG and rebases pointers", [] {
        control::RuntimeEngineState native;
        control::MarblesEngine original, restored; original.init(42); restored.init(99);
        control::EngineParameters p; p.rate=48;p.xClock=3;p.tDeja=1;p.xDeja=2;
        control::EngineInput in; control::EngineOutput a,b;
        auto input=[&](int tick) { for(int i=0;i<5;++i) in.ppq[i]=(tick+i)/16000.; };
        for(int tick=0;tick<1000;tick+=5) {input(tick);original.process(p,in,a);}
        resetGuards(); bool applied;
        { RealtimeScope scope; original.captureRuntime(native);applied=restored.applyRuntime(native); }
        REQUIRE(applied && guardCounts().clean());
        for(int tick=1000;tick<16000;tick+=5) {
            input(tick);original.process(p,in,a);restored.process(p,in,b);
            for(int i=0;i<5;++i) {
                for(int lane=0;lane<4;++lane) REQUIRE(a.volts[i][lane]==b.volts[i][lane]);
                for(int lane=0;lane<3;++lane) REQUIRE(a.gates[i][lane]==b.gates[i][lane] && a.noteGates[i][lane]==b.noteGates[i][lane]);
            }
        }
        control::EngineSnapshot before,after;restored.save(before);
        REQUIRE(!restored.applyRuntime(control::RuntimeEngineState{})); restored.save(after);
        REQUIRE(before.bytes==after.bytes && before.size==after.size);
    });
    return failures?1:0;
}
