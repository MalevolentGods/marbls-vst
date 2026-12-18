// SPDX-License-Identifier: AGPL-3.0-only
#include "PatternFixture.h"
#include "state/PatternActions.h"
#include <limits>
using namespace marbls;
namespace {
state::PatternSeed sequence(const state::PatchState& p){return {p.working.seedSequence,p.working.actionOrdinal,p.working.latestSeed};}
state::PatternSeed independentStep(state::PatternSeed previous){
    const auto value=previous.sequence*UINT64_C(6364136223846793005)+UINT64_C(1442695040888963407);
    auto seed=std::uint32_t(value>>32)^std::uint32_t(value);if(!seed)seed=1;
    if(seed==previous.seed)seed=seed==UINT32_MAX?1:seed+1;
    return {value,previous.ordinal+1,seed};
}
void checkReseed(const state::PatchState& before,const state::PatchState& after){
    const auto expected=independentStep(sequence(before));REQUIRE(sequence(after)==expected && expected.seed!=before.working.latestSeed);
    control::MarblesEngine fresh;fresh.init(expected.seed);REQUIRE(after.working.engine==test::coreArchive(fresh));
    REQUIRE(after.controls==before.controls && after.sample==before.sample && after.region==before.region && after.slices==before.slices && after.media==before.media);
    REQUIRE(after.captured==before.captured && after.factoryScales==before.factoryScales);
    REQUIRE(after.working.initialRestart==(before.captured.present?before.working.initialRestart:after.working.engine));
}
}
int main(){int failures=0;
    failures+=test::run("private action seed sequence has fixed portable golden values",[]{
        constexpr state::PatternSeed golden[]={{0x6c576fac43fd007c,1,0x2faa6fd0},{0x826886b3864a1b1b,2,0x04229da8},
            {0xa5fae1992097aa0e,3,0x856d4b97},{0x620355cd119357c5,4,0x73900208},{0xcba276b4b881a9f0,5,0x7323df44},
            {0x802181e6e230707f,6,0x6211f199},{0x8dceb534efa548a2,7,0x626bfd96},{0x10bf51ed74c7a3c9,8,0x6478f224}};
        state::PatternSeed value{1,0,1};for(auto expected:golden){auto next=state::nextPatternSeed(value);REQUIRE(next && *next==expected);value=*next;}
        // Valid persisted sequence values include zero and the uint64 maximum.
        for(auto start:{UINT64_C(0),UINT64_MAX}){value={start,17,0x12345678};auto next=state::nextPatternSeed(value);REQUIRE(next && *next==independentStep(value));}
        value={1,7,0x2faa6fd0};auto collision=state::nextPatternSeed(value);REQUIRE(collision && collision->seed==0x2faa6fd1);
    });
    failures+=test::run("invalid and exhausted seed actions are rejected",[]{
        REQUIRE(!state::nextPatternSeed({1,0,0}));REQUIRE(!state::nextPatternSeed({1,UINT64_MAX,1}));
    });
    failures+=test::run("New Pattern without capture establishes exact immediate restart and persisted intent",[]{
        test::PatternHost f;f.edit(0x100,12);f.edit(0x325,7.37);f.process(512);f.process(0,false);auto before=f.save();
        auto accepted=f.service->newPattern();REQUIRE(accepted.status==state::AcceptStatus::Accepted);auto after=f.save();checkReseed(before,after);
        REQUIRE(after.pendingIntentCount==1 && after.pendingIntents[0].kind==state::IntentKind::NewPattern && after.pendingIntents[0].seed==after.working.latestSeed && after.pendingIntents[0].revision==accepted.revision);
        auto bytes=test::encoded(after);state::PatchState decoded;REQUIRE(state::decodeState(bytes,decoded)==state::StateError::None && decoded==after);
        test::BoundaryProbe probe;f.host->setProbe(&probe);test::resetGuards();f.process(0,false);REQUIRE(test::guardCounts().clean());f.host->setProbe(nullptr);
        auto applied=f.save();checkReseed(before,applied);REQUIRE(applied.pendingIntentCount==0);
    });
    failures+=test::run("New Pattern preserves captured baseline and Reset restores it",[]{
        test::PatternHost f;f.process(512);f.process(0,false);REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);f.process(0,false);
        f.edit(0x100,-12);f.edit(0x325,12);auto before=f.save();REQUIRE(before.captured.present);
        REQUIRE(f.service->newPattern().status==state::AcceptStatus::Accepted);checkReseed(before,f.save());f.process(0,false);checkReseed(before,f.save());
        REQUIRE(f.service->resetToCapture().status==state::AcceptStatus::Accepted);auto reset=f.save();
        REQUIRE(reset.captured==before.captured && reset.working.engine==before.captured.restart && reset.controls==before.captured.controls);
        REQUIRE(reset.working.seedSequence==before.captured.seedSequence && reset.working.actionOrdinal==before.captured.actionOrdinal);
    });
    failures+=test::run("interleaved New Pattern actions never advance another instance",[]{
        test::PatternHost a,b;auto savedB=b.save();
        for(unsigned i=0;i<8;++i){auto before=a.save();REQUIRE(a.service->newPattern().status==state::AcceptStatus::Accepted);checkReseed(before,a.save());
            a.process(0,false);REQUIRE(b.save()==savedB);auto savedA=a.save();before=b.save();
            REQUIRE(b.service->newPattern().status==state::AcceptStatus::Accepted);checkReseed(before,b.save());b.process(0,false);
            REQUIRE(a.save()==savedA);savedB=b.save();}
    });
    failures+=test::run("failed command admission cannot consume a private action seed",[]{
        test::PatternHost f;bool busy=false;
        for(unsigned i=0;i<40;++i){auto before=f.save();auto result=f.service->newPattern();
            if(result.status==state::AcceptStatus::Busy){REQUIRE(f.save()==before);busy=true;break;}
            REQUIRE(result.status==state::AcceptStatus::Accepted);checkReseed(before,f.save());}
        REQUIRE(busy);
    });
    return failures?1:0;
}
