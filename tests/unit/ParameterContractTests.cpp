// SPDX-License-Identifier: AGPL-3.0-only
#include "plugin/PluginIds.h"
#include "plugin/Parameters.h"
#include "TestHarness.h"
#include <cmath>
#include <limits>
#include <set>
using namespace marbls::plugin;
namespace {
void near(double a, double b) { REQUIRE(std::abs(a - b) < 1e-12); }
const Parameter& descriptor(ParamId id) { auto* p = findParameter(id); REQUIRE(p); return *p; }
void check(ParamId id, double low, double high, double initial) {
    const auto& p = descriptor(id);
    REQUIRE(p.minimum == low && p.maximum == high && p.defaultValue == initial);
    near(toNormalized(id, low).value(), 0);
    near(toNormalized(id, high).value(), 1);
    near(toPhysical(id, 0).value(), low);
    near(toPhysical(id, 1).value(), high);
}
}
int main() {
    int result = 0;
    result |= marbls::test::run("sparse parameter IDs retain exact descriptor indices and holes", [] {
        const auto table=parameters();
        auto check=[&](ParamId id){
            std::optional<std::size_t> expected;
            for(std::size_t i=0;i<table.size();++i)
                if(table[i].id==id)expected=i;
            REQUIRE(parameterIndex(id)==expected);
            REQUIRE(findParameter(id)==(expected?&table[*expected]:nullptr));
        };
        for(ParamId id=0;id<=0x400;++id)check(id);
        for(const auto& descriptor:table){
            check(descriptor.id);
            check(descriptor.id | 0x80000000u);
        }
        check(std::numeric_limits<ParamId>::max());
    });
    result |= marbls::test::run("per lane beat and random trigger controls", [] {
        for(unsigned lane=0;lane<3;++lane){
            check(0x30c+lane*0x20,0,2,0);
            check(0x30d+lane*0x20,.125,4,1);
            for(double interval:{.125,.25,.5,1.,2.,4.})
                near(*toPhysical(0x30d+lane*0x20,*toNormalized(0x30d+lane*0x20,interval)),interval);
            REQUIRE(!toNormalized(0x30d+lane*0x20,.75));
        }
    });
    result |= marbls::test::run("fixed plugin identity", [] {
        REQUIRE(processorUid == (std::array<std::uint32_t,4>{0xDEC67F85,0xC62E4A2A,0xAE8A10AF,0x3EF67D81}));
        REQUIRE(controllerUid == (std::array<std::uint32_t,4>{0x46F71739,0x09AB4C10,0x93D7474E,0xE29DB2BE}));
        REQUIRE(product == "MARBLS" && bundle == "com.malevolentgods.marbls");
        REQUIRE(manufacturerCode == "Mlvg" && compatibilityCode == "Mmuc");
    });
    result |= marbls::test::run("64 fixed parameter IDs and editor exclusions", [] {
        REQUIRE(parameters().size() == 64);
        const std::string_view global[] = {"rate","clockRange","rhythmModel","rhythmBias","jitter","dejaVu","loopLength","rhythmMemory","xMemory","spread","xBias","steps","xRange","diversity","scale","xClock"};
        const std::string_view playback[] = {"triggerSource","restartMode","outputDb","fadeInMs","fadeOutMs","bypass"};
        const std::string_view lane[] = {"enabled","levelDb","pan","position","positionAmount","transpose","pitchAmount","length","lengthAmount","direction","reverseAmount"};
        std::set<ParamId> unique;
        for (int i=0;i<16;++i) REQUIRE(descriptor(0x100+i).key == global[i]);
        for (int i=0;i<6;++i) REQUIRE(descriptor(0x200+i).key == playback[i]);
        for (int n=0;n<3;++n) for(int i=0;i<11;++i) REQUIRE(descriptor(0x300+n*0x20+i).key == lane[i]);
        for (const auto& p : parameters()) {
            REQUIRE(unique.insert(p.id).second);
            REQUIRE(!p.title.empty());
            for (auto action : {"import","cancel","relink","collect","portableSave","portableLoad","region","slices","audition","capture","reset","newPattern","panic"}) REQUIRE(p.key != action);
            REQUIRE(p.bypass == (p.id == 0x205));
        }
        REQUIRE(!findParameter(0x30e) && !findParameter(0x31f) && !findParameter(0xffffffff));
    });
    result |= marbls::test::run("enum order and nonuniform loop lengths", [] {
        const std::string_view models[] = {"Coin toss","Clusters","Drums","Independent","Divider","Three states","Markov"};
        for(int i=0;i<7;++i) REQUIRE(descriptor(0x102).choices[i] == models[i]);
        const int lengths[] = {1,2,3,4,5,6,7,8,10,12,14,16};
        REQUIRE(descriptor(0x106).choiceCount == 12);
        for(int i=0;i<12;++i) {
            near(toPhysical(0x106, i/11.).value(), lengths[i]);
            near(toNormalized(0x106, lengths[i]).value(), i/11.);
        }
        REQUIRE(!toNormalized(0x106, 9) && !toNormalized(0x106, 15));
        const std::pair<ParamId,std::string_view> lists[] = {
            {0x101,"Slow /4|Normal|Fast x4"},{0x107,"Off|On|Locked"},{0x108,"Off|On|Locked"},
            {0x10c,"0 to 2 V|0 to 5 V|-5 to 5 V"},{0x10d,"Identical|Bump|Tilt"},
            {0x10e,"Major|Minor|Pentatonic|Pelog|Bhairav|Shri"},{0x10f,"Each t output|All from t1|All from t2|All from t3"},
            {0x200,"Host|MIDI"},{0x201,"Repeatable|Fresh"},{0x309,"Forward|Reverse"}};
        for (auto [id, expected] : lists) {
            std::string actual;
            const auto& p = descriptor(id);
            for(int i=0;i<p.choiceCount;++i) {if(i)actual+='|';actual+=p.choices[i];}
            REQUIRE(actual == expected);
        }
        REQUIRE(!toNormalized(0x102, .5));
        near(toPhysical(0x200, .499).value(), 0); near(toPhysical(0x200, .5).value(), 1);
    });
    result |= marbls::test::run("physical ranges defaults and linear normalization", [] {
        check(0x100,-60,60,0); check(0x101,0,2,1); check(0x102,0,6,0);
        check(0x103,0,1,.5);check(0x104,0,1,0);check(0x105,0,1,.5);check(0x106,1,16,8);
        check(0x107,0,2,0);check(0x108,0,2,0);check(0x109,0,1,.5);check(0x10a,0,1,.5);
        check(0x10b,0,1,.65);check(0x10c,0,2,2);check(0x10d,0,2,0);check(0x10e,0,5,0);check(0x10f,0,3,0);
        check(0x200,0,1,0);check(0x201,0,1,0);check(0x202,-60,0,-12);check(0x203,1,100,5);check(0x204,1,100,5);check(0x205,0,1,0);
        for(int lane=0;lane<3;++lane) {
            const auto base=0x300+lane*0x20;
            check(base,0,1,lane==1);check(base+1,-60,0,0);check(base+2,-1,1,0);check(base+3,0,1,.5);
            check(base+4,0,1,1);check(base+5,-24,24,0);check(base+6,0,1,0);check(base+7,.01,1,1);
            check(base+11,1,8,8);
            for(unsigned v=1;v<=8;++v)near(toPhysical(base+11,*toNormalized(base+11,v)).value(),v);
            check(base+8,0,1,0);check(base+9,0,1,0);check(base+10,0,1,0);
        }
        for (const auto& p : parameters()) if(!p.choiceCount)
            for(double n : {.125,.3,.5,.875}) {
                near(toPhysical(p.id,n).value(),p.minimum+n*(p.maximum-p.minimum));
                near(toNormalized(p.id,toPhysical(p.id,n).value()).value(),n);
            }
        near(toPhysical(0x305,.51).value(),.48); // Transpose is continuous, not rounded.
        near(toNormalized(0x202,-12).value(),.8);
    });
    result |= marbls::test::run("invalid controls never mutate the prior values", [] {
        auto values=defaultParameters(); REQUIRE(validParameters(values));
        REQUIRE(parameters().size()==64);
        for(const auto& p:parameters()) {
            REQUIRE(values.values[parameterIndex(p.id).value()]==p.defaultValue);
            for(double bad : {p.minimum-1,p.maximum+1,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}) {
                auto before=values;
                REQUIRE(!setParameter(values,p.id,bad));REQUIRE(values==before);
                REQUIRE(!toNormalized(p.id,bad));
            }
            for(double bad : {-1.,1.01,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}) REQUIRE(!toPhysical(p.id,bad));
            REQUIRE(setParameter(values,p.id,p.maximum));REQUIRE(validParameters(values));
        }
        auto before=values; REQUIRE(!setParameter(values,0xffffffff,0)); REQUIRE(values==before);
        for(std::size_t i=0;i<64;++i) {auto broken=values;broken.values[i]=std::numeric_limits<double>::quiet_NaN();REQUIRE(!validParameters(broken));}
    });
    return result;
}
