// SPDX-License-Identifier: AGPL-3.0-only
#include "ReferenceRun.h"
#include <set>
using namespace marbls::reference;
int main(){int failures=0;
    failures+=marbls::test::run("all independent memory modes clocks and Deja Vu extremes retain exact reference behavior",[]{
        unsigned index=0;std::uint64_t blocks=0;
        for(int rhythm=0;rhythm<3;++rhythm)for(int x=0;x<3;++x)for(float deja:{0.f,.0001f,.5f,.9999f,1.f})for(int xClock=0;xClock<5;++xClock)for(int clock=0;clock<3;++clock){
            Parameters p;p.tDeja=rhythm;p.xDeja=x;p.deja=deja;p.xClock=xClock;p.clock=clock;p.rate=60;p.length=4;p.jitter=.35f;
            Session expected(production(),42),actual(candidate(),42),noise(candidate(),123);
            for(int tick=0;tick<8000;tick+=5){auto in=inputAt(tick,200,275);auto a=expected.process(p,in);noise.process(p,inputAt(tick+55));auto b=actual.process(p,in);equal(a,b,index,tick);finite(b);++blocks;}
            ++index;
        }
        REQUIRE(index==675);std::cout<<index<<" mode/clock/extreme combinations; "<<blocks<<" exact native blocks\n";
    });
    failures+=marbls::test::run("Y continues evolving with both Rhythm and X locked",[]{
        Parameters p;p.clock=1;p.rate=60;p.length=4;p.tDeja=2;p.xDeja=2;p.deja=1;p.yDivision=1;
        Session expected(production(),42),actual(candidate(),42);std::set<std::uint32_t> y;
        for(int tick=0;tick<320000;tick+=5){auto in=inputAt(tick);auto a=expected.process(p,in),b=actual.process(p,in);equal(a,b,675,tick);
            if(tick>=160000)for(unsigned frame=0;frame<5;++frame)y.insert(b.volts[frame][3]);}
        REQUIRE(y.size()>8);std::cout<<y.size()<<" distinct Y values after locked-memory warmup\n";
    });
    return failures?1:0;
}
