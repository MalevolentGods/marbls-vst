// SPDX-License-Identifier: AGPL-3.0-only
#include "control/MarblesEngine.h"
#include "TestHarness.h"
#include "../reference/ReferenceRun.h"
#include <cstring>
using namespace marbls::control;
bool same(const EngineSnapshot& a,const EngineSnapshot& b) {
    return a.size==b.size && std::equal(a.bytes.begin(),a.bytes.begin()+a.size,b.bytes.begin());
}
EngineSnapshot populated(MarblesEngine& engine) {
    engine.init(0x9abcdef0);EngineParameters p;p.clock=1;p.rate=60;p.model=6;
    EngineInput input;EngineOutput output;for(int i=0;i<1000;++i)engine.process(p,input,output);
    EngineSnapshot state;engine.save(state);REQUIRE(state.size>0);return state;
}
int main() {
    int result=0;
    result |= marbls::test::run("reused archive full native continuation", [] {
        MarblesEngine source,restored;auto snapshot=populated(source);REQUIRE(snapshot.size<=32768);
        REQUIRE(restored.restore(snapshot));EngineSnapshot roundtrip;restored.save(roundtrip);REQUIRE(same(snapshot,roundtrip));
        EngineParameters p;p.clock=1;p.rate=60;p.model=6;EngineInput input;EngineOutput a,b;
        for(int i=0;i<5000;++i) {
            source.process(p,input,a);restored.process(p,input,b);
            REQUIRE(std::memcmp(a.volts,b.volts,sizeof(a.volts))==0);
            REQUIRE(std::memcmp(a.gates,b.gates,sizeof(a.gates))==0);
            REQUIRE(std::memcmp(a.noteGates,b.noteGates,sizeof(a.noteGates))==0);
        }
    });
    result |= marbls::test::run("failed reused restore preserves active engine", [] {
        MarblesEngine active;const auto original=populated(active);
        for(auto size:{0u,1u,7u,original.size-1,original.size+1,32769u}) {
            auto bad=original;bad.size=size;REQUIRE(!active.restore(bad));
            EngineSnapshot after;active.save(after);REQUIRE(same(original,after));
        }
    });
    result |= marbls::test::run("core float fields reject noncanonical high bits", [] {
        MarblesEngine active;auto original=populated(active);auto bad=original;
        // Field order: RNG u32 slot, host_phase_valid bool slot, host_ratio f32 slot.
        bad.bytes[23]=1;REQUIRE(!active.restore(bad));
        EngineSnapshot after;active.save(after);REQUIRE(same(original,after));
    });
    result |= marbls::test::run("archive continuation across the full control matrix", [] {
        using Parameters=EngineParameters;
        constexpr Parameters cases[]={
#include "../reference/ReferenceCases.inc"
        };
        for(const auto& p:cases) {
            MarblesEngine source,restored;source.init(42);EngineInput input;EngineOutput a,b;
            for(int tick=0;tick<7680;tick+=5) {
                const auto in=marbls::reference::inputAt(tick);
                for(int i=0;i<5;++i) {input.t[i]=in.t[i];input.x[i]=in.x[i];input.ppq[i]=in.ppq[i];}
                if(tick==2560) {
                    EngineSnapshot snapshot,roundtrip;source.save(snapshot);REQUIRE(snapshot.size>0);
                    REQUIRE(restored.restore(snapshot));restored.save(roundtrip);REQUIRE(same(snapshot,roundtrip));
                }
                source.process(p,input,a);
                if(tick>=2560) {
                    restored.process(p,input,b);
                    REQUIRE(std::memcmp(a.volts,b.volts,sizeof(a.volts))==0);
                    REQUIRE(std::memcmp(a.gates,b.gates,sizeof(a.gates))==0);
                    REQUIRE(std::memcmp(a.noteGates,b.noteGates,sizeof(a.noteGates))==0);
                }
            }
        }
    });
    return result;
}
