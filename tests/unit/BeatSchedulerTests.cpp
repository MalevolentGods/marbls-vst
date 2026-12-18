// SPDX-License-Identifier: AGPL-3.0-only
#include "control/BeatScheduler.h"
#include "TestHarness.h"
#include <vector>
#include <limits>
using namespace marbls;
using Scheduler=control::BeatScheduler;
namespace {
plugin::ParameterValues settings(unsigned mode,double interval=1){auto p=plugin::defaultParameters();
    for(unsigned lane=0;lane<3;++lane){REQUIRE(plugin::setParameter(p,0x30c+lane*0x20,mode));REQUIRE(plugin::setParameter(p,0x30d+lane*0x20,interval));}return p;}
std::vector<unsigned> events(unsigned rate,double interval,unsigned partition){
    auto p=settings(1,interval);state::BeatState s;std::vector<unsigned> result;
    const unsigned length=unsigned(2*interval*rate)+64,delay=(5*rate+31999)/32000;
    for(unsigned at=0;at<length;){const auto count=std::min(partition,length-at);
        for(unsigned i=0;i<count;++i)if(Scheduler::advance(s,double(at+i)*2/rate,2./rate,delay,p)&1)result.push_back(at+i);at+=count;}
    return result;
}
}
int main(){int failures=0;
    failures+=test::run("six divisions preserve exact host grid and latency at all rates and partitions",[]{
        for(unsigned rate:{44100,48000,88200,96000,176400,192000})for(double interval:Scheduler::intervals){
            const auto reference=events(rate,interval,257);const unsigned delay=(5*rate+31999)/32000;
            REQUIRE(reference.size()>=4);
            for(unsigned i=0;i<reference.size();++i)REQUIRE(std::abs(double(reference[i])-std::ceil(i*interval*rate/2)-delay)<=1);
            REQUIRE(reference==events(rate,interval,64));
        }
    });
    failures+=test::run("random gaps are independent permitted repeatable and resumable",[]{
        auto p=settings(2);state::BeatState a;a.random=Scheduler::seeds(123);auto b=a;
        std::array<std::vector<unsigned>,3> trace;std::array<unsigned,6> bins{};
        for(unsigned n=0;n<100000;++n){auto mask=Scheduler::advance(a,n/8.,.125,0,p);
            REQUIRE(mask==Scheduler::advance(b,n/8.,.125,0,p));
            for(unsigned lane=0;lane<3;++lane)if(mask&(1u<<lane)){auto& t=trace[lane];if(!t.empty()){
                const auto gap=(n-t.back())/8.;auto found=std::find(Scheduler::intervals.begin(),Scheduler::intervals.end(),gap);REQUIRE(found!=Scheduler::intervals.end());if(!lane)++bins[found-Scheduler::intervals.begin()];}t.push_back(n);}
            if(n==12345)b=a;
        }
        REQUIRE(trace[0]!=trace[1] && trace[1]!=trace[2]);for(auto count:bins)REQUIRE(count>500);
        REQUIRE(a==b && Scheduler::valid(a));
        const auto saved=a.random;Scheduler::restart(a,Scheduler::seeds(123),false);REQUIRE(a.random==saved && !a.running);
        Scheduler::restart(a,Scheduler::seeds(123),true);REQUIRE(a.random==Scheduler::seeds(123));
    });
    failures+=test::run("grid joining mode changes tempo and discontinuity cancel stale events",[]{
        auto p=settings(1,1);state::BeatState s;
        REQUIRE(Scheduler::advance(s,.3,.1,2,p)==0);REQUIRE(s.lanes[0].nextPpq==1);
        for(unsigned n=4;n<=10;++n)REQUIRE(Scheduler::advance(s,n/10.,.1,2,p)==0);
        REQUIRE(plugin::setParameter(p,0x30c,0));
        REQUIRE(Scheduler::advance(s,1.1,.05,2,p)==0);
        REQUIRE(Scheduler::advance(s,1.15,.05,2,p)==6); // Lane 1's pending event was cancelled.
        REQUIRE(Scheduler::discontinuity(s,4,.05));Scheduler::restart(s,Scheduler::seeds(1),true);
        REQUIRE(Scheduler::advance(s,4,.05,2,p)==0);
        REQUIRE(Scheduler::advance(s,4.05,.05,2,p)==0);REQUIRE(Scheduler::advance(s,4.1,.05,2,p)==6);
        REQUIRE(plugin::setParameter(p,0x32d,.5));
        Scheduler::advance(s,4.15,.05,2,p);REQUIRE(s.lanes[1].nextPpq==4.5);
        Scheduler::stop(s);REQUIRE(!s.running);for(auto mask:s.pending)REQUIRE(mask==0);
        REQUIRE(Scheduler::advance(s,NAN,.1,2,p)==0 && !s.running);
        s.random[0]=0;REQUIRE(!Scheduler::valid(s));
    });
    failures+=test::run("descriptor 63 and every lane index retain exact mappings",[]{
        for(unsigned lane=0;lane<3;++lane){REQUIRE(*plugin::parameterIndex(0x30c+lane*0x20)==58+2*lane);REQUIRE(*plugin::parameterIndex(0x30d+lane*0x20)==59+2*lane);}
        REQUIRE(plugin::parameters().size()==64);
    });
    return failures?1:0;
}
