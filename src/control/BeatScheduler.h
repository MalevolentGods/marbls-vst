// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "state/BeatState.h"
#include "plugin/Parameters.h"
#include <algorithm>
#include <cmath>
namespace marbls::control {
class BeatScheduler {
public:
    static constexpr std::array<double,6> intervals{.125,.25,.5,1,2,4};
    static state::BeatSeeds seeds(std::uint32_t seed) noexcept {
        state::BeatSeeds result{};
        for(unsigned i=0;i<3;++i){
            std::uint64_t x=std::uint64_t(seed)+0x9e3779b97f4a7c15ull*(i+1);
            x=(x^(x>>30))*0xbf58476d1ce4e5b9ull;x=(x^(x>>27))*0x94d049bb133111ebull;x^=x>>31;
            result[i]=std::uint32_t(x%2147483646)+1;
        }
        return result;
    }
    static bool validSeeds(const state::BeatSeeds& seeds) noexcept {
        for(auto seed:seeds)if(!seed || seed>=2147483647)return false;return true;
    }
    static bool valid(const state::BeatState& s) noexcept {
        if(!validSeeds(s.random) || s.head>=32 || !std::isfinite(s.expectedPpq) || std::abs(s.expectedPpq)>1e12)return false;
        for(auto mask:s.pending)if(mask>7)return false;
        for(auto x:s.latestX)if(!std::isfinite(x))return false;
        for(const auto& lane:s.lanes)if(lane.mode>2 || !std::isfinite(lane.nextPpq) || std::abs(lane.nextPpq)>1e12 ||
            std::find(intervals.begin(),intervals.end(),lane.interval)==intervals.end())return false;
        return true;
    }
    static void stop(state::BeatState& s) noexcept {
        const auto random=s.random;s={};s.random=random;
    }
    static void restart(state::BeatState& s,const state::BeatSeeds& baseline,bool repeatable) noexcept {
        if(repeatable)s.random=baseline;stop(s);
    }
    static double nextInterval(std::uint32_t& random) noexcept {
        // Park-Miller's 2,147,483,646 nonzero states divide evenly into six bins.
        // Fixed work, independent per-lane state, no rejection loop or core RNG use.
        random=std::uint32_t(std::uint64_t(random)*48271%2147483647);
        return intervals[(random-1)%6];
    }
    static bool discontinuity(const state::BeatState& s,double ppq,double step) noexcept {
        return s.running && std::abs(ppq-s.expectedPpq)>std::max(1e-9,step*.25);
    }
    static std::uint8_t advance(state::BeatState& s,double ppq,double step,unsigned latency,const plugin::ParameterValues& values) noexcept {
        if(!std::isfinite(ppq) || std::abs(ppq)>1e12 || !std::isfinite(step) || step<=0 || latency>=32){stop(s);return 0;}
        if(discontinuity(s,ppq,step))stop(s);
        constexpr double epsilon=1e-10;
        // Appended descriptor indices are stable across state versions.
        for(unsigned lane=0;lane<3;++lane){
            const auto mode=unsigned(values.values[58+2*lane]);
            const auto interval=values.values[59+2*lane];
            auto& timing=s.lanes[lane];const auto bit=std::uint8_t(1u<<lane);
            if(mode!=timing.mode || (mode==1 && interval!=timing.interval)){
                timing.armed=false;for(auto& mask:s.pending)mask&=std::uint8_t(~bit);
            }
            timing.mode=mode;timing.interval=interval;
            if(!mode){timing.armed=false;continue;}
            if(!timing.armed){const auto grid=mode==1?interval:.125;timing.nextPpq=std::ceil((ppq-epsilon)/grid)*grid;timing.armed=true;}
            if(ppq+epsilon>=timing.nextPpq){
                s.pending[(s.head+latency)%32]|=bit;
                timing.nextPpq+=mode==1?interval:nextInterval(s.random[lane]);
                // Pathological tempos can cross multiple boundaries in one sample.
                // Admit at most one per lane/sample and skip missed boundaries.
                if(timing.nextPpq<ppq+step-epsilon){const auto grid=mode==1?interval:.125;timing.nextPpq=std::ceil((ppq+step-epsilon)/grid)*grid;}
            }
        }
        const auto result=s.pending[s.head];s.pending[s.head]=0;s.head=(s.head+1)%32;
        s.expectedPpq=ppq+step;s.running=true;return result;
    }
};
}
