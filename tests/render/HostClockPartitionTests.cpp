// SPDX-License-Identifier: AGPL-3.0-only
#include "ClockBridgeFixture.h"
#include "RealtimeGuards.h"
using namespace marbls;
using namespace marbls::test;
int main() {
    int failures=0;
    for(auto rate:rates) failures+=run("block partitions and zero notifications rate "+std::to_string(rate), [rate] {
        {
            std::vector<HostControlSample> inputs(rate);
            for(unsigned i=0;i<rate;++i) inputs[i]=inputAtHost(i,rate);
            auto expected=oracle(rate,rate);
            for(unsigned partition:{1,7,64,128,512,65536,0}) {
                ClockBridge bridge; REQUIRE(bridge.prepare(rate,42));bridge.start();
                std::vector<ControlDelivery> actual;actual.reserve(rate);auto sink=collect(actual);
                unsigned offset=0,random=17;
                resetGuards(); bool okay=true;
                { RealtimeScope scope;
                  while(offset<rate) {
                    random=random*1664525u+1013904223u;
                    auto count=std::min(partition?partition:1+random%1024,rate-offset);
                    okay &= bridge.process({},sink);
                    okay &= bridge.process(std::span(inputs.data()+offset,count),sink); offset+=count;
                  }
                }
                REQUIRE(okay && guardCounts().clean()); REQUIRE(actual==expected);
                auto before=bridge.clock(); REQUIRE(bridge.process({},sink)); REQUIRE(bridge.clock()==before);
            }
        }
    });
    failures+=run("partial native blocks and delayed frames continue across owned snapshots", [] {
        for(auto rate:rates) for(unsigned cut:{1,7,37,137,511}) {
            ClockBridge a,b; REQUIRE(a.prepare(rate,42) && b.prepare(rate,42));a.start();
            render(a,rate,cut);control::BridgeContinuation saved; a.capture(saved);
            auto expected=render(a,rate,1000,cut);
            REQUIRE(b.resume(saved)); REQUIRE(b.clock()==saved.clock);
            REQUIRE(render(b,rate,1000,cut)==expected);
            auto before=b.clock(); auto corrupt=saved;corrupt.clock.partialCount=5;
            REQUIRE(!b.resume(corrupt));REQUIRE(b.clock()==before);
            corrupt=saved;corrupt.clock.delayCount=33;
            REQUIRE(!b.resume(corrupt));REQUIRE(b.clock()==before);
            corrupt=saved;corrupt.clock.hostRate=12345;
            REQUIRE(!b.resume(corrupt));REQUIRE(b.clock()==before);
        }
    });
    failures+=run("integer scheduling remains exact past the double integer range", [] {
        for(auto rate:rates) {
            ClockBridge local,shifted; REQUIRE(local.prepare(rate,42) && shifted.prepare(rate,42));local.start();
            render(local,rate,137);control::BridgeContinuation saved;local.capture(saved);
            auto expected=render(local,rate,1000,137);
            const std::uint64_t seconds=std::uint64_t(1)<<40;
            const auto hostShift=seconds*rate,nativeShift=seconds*32000;
            saved.clock.hostSample+=hostShift;saved.clock.nativeTick+=nativeShift;saved.clock.nextOrdinal+=nativeShift;
            for(unsigned i=0;i<saved.clock.delayCount;++i) {
                auto& f=saved.clock.delayed[(saved.clock.delayHead+i)%32];
                f.dueSample+=hostShift;f.nativeTick+=nativeShift;f.ordinal+=nativeShift;
            }
            for(auto& value:expected) {value.frame.dueSample+=hostShift;value.frame.nativeTick+=nativeShift;value.frame.ordinal+=nativeShift;}
            REQUIRE(shifted.resume(saved)); REQUIRE(render(shifted,rate,1000,137)==expected);
        }
    });
    failures+=run("invalid derived context suspends without stale output", [] {
        ClockBridge bridge;REQUIRE(bridge.prepare(48000,42));bridge.start();render(bridge,48000,7);
        auto input=inputAtHost(7,48000);input.beatsPerSample=std::numeric_limits<double>::max();
        REQUIRE(!bridge.advance(input)); REQUIRE(bridge.faulted() && bridge.clock().delayCount==0);
        bridge.start();REQUIRE(render(bridge,48000,500)==oracle(48000,500));
    });
    return failures?1:0;
}
