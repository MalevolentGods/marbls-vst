// SPDX-License-Identifier: AGPL-3.0-only
#include "TestHarness.h"
#include "plugin/RuntimeDiagnostics.h"
#include <limits>
#include <thread>
#include <atomic>
using namespace marbls::plugin;
int main() {
    int failures = 0;
    failures += marbls::test::run("exact quarter-deadline: all 18 configurations", [] {
        for (auto rate : {44100u,48000u,88200u,96000u,176400u,192000u})
            for (auto frames : {64u,128u,512u}) {
                // Clock scale makes the threshold an exact integer tick.
                Timebase clock{1,4*rate};
                auto threshold = std::uint64_t(frames)*1000000000;
                REQUIRE(belowQuarterDeadline(threshold-1,clock,frames,rate));
                REQUIRE(!belowQuarterDeadline(threshold,clock,frames,rate));
                REQUIRE(!belowQuarterDeadline(threshold+1,clock,frames,rate));
                for(auto delta : {threshold-1,threshold,threshold+1}) {
                    RuntimeDiagnostics d(clock); d.end(d.begin(0,frames,rate),delta);
                    TimingSample s; REQUIRE(d.drain(s)); TimingAssessment a(clock); a.observe(s);
                    REQUIRE(a.samplesComplete(d.stats()));
                    REQUIRE(a.complete(d.stats())==(delta<threshold));
                }
            }
        REQUIRE(belowQuarterDeadline(666666,{1,1},128,48000));
        REQUIRE(!belowQuarterDeadline(666667,{1,1},128,48000));
        REQUIRE(!belowQuarterDeadline(0,{0,1},128,48000));
        REQUIRE(!belowQuarterDeadline(0,{1,0},128,48000));
        REQUIRE(!belowQuarterDeadline(0,{1,1},0,48000));
        REQUIRE(!belowQuarterDeadline(0,{1,1},128,0));
        REQUIRE(!belowQuarterDeadline(std::numeric_limits<std::uint64_t>::max(),
                                     {0xffffffff,1},65536,192000));
    });
    failures += marbls::test::run("complete timing counters histogram maximum", [] {
        RuntimeDiagnostics d({1,1});
        for (auto ticks : {0u,1u,2u,3u,128u,1000u}) d.end(d.begin(10,128,48000),10+ticks);
        auto s=d.stats();
        REQUIRE(s.begun==6 && s.completed==6 && s.lost==0 && s.invalid==0);
        REQUIRE(s.maximum==1000 && s.histogram[0]==1 && s.histogram[1]==1 && s.histogram[2]==2);
        TimingAssessment a(d.timebase()); TimingSample sample; unsigned count=0;
        while (d.drain(sample)) { a.observe(sample); ++count; }
        REQUIRE(count==6 && a.measuredCallbacks()==6 && a.complete(s));
        REQUIRE(!d.drain(sample));
    });
    failures += marbls::test::run("missing duplicate lost and invalid records invalidate", [] {
        RuntimeDiagnostics d({1,1}); TimingAssessment a(d.timebase());
        auto first=d.begin(10,128,48000); d.end(first,11);
        TimingSample sample; REQUIRE(d.drain(sample)); a.observe(sample);
        REQUIRE(a.complete(d.stats()));
        d.begin(20,128,48000); // Deliberately never ended.
        REQUIRE(!a.complete(d.stats()));
        d.end(first,21); // Duplicate cannot conceal the missing entry.
        REQUIRE(!a.complete(d.stats()));
        RuntimeDiagnostics lost({1,1});
        for (std::size_t i=0;i<RuntimeDiagnostics::capacity+1;++i) lost.end(lost.begin(i,128,48000),i);
        REQUIRE(lost.stats().lost==1);
        TimingAssessment b(lost.timebase()); while(lost.drain(sample)) b.observe(sample);
        REQUIRE(!b.complete(lost.stats()));
        RuntimeDiagnostics invalid({1,1}); invalid.end(invalid.begin(10,128,48000),9);
        REQUIRE(invalid.stats().invalid!=0);
        REQUIRE(!TimingAssessment({1,1}).complete({}));
        RuntimeDiagnostics omitted({1,1}); omitted.end(omitted.begin(0,128,48000),1);
        REQUIRE(omitted.drain(sample));
        REQUIRE(!TimingAssessment({1,1}).complete(omitted.stats()));
    });
    failures += marbls::test::run("zero notifications and lifecycle are counted separately", [] {
        RuntimeDiagnostics d({1,1});
        d.end(d.begin(0,0,48000),10);
        d.end(d.begin(0,0,48000,EntryKind::SetProcessing),20);
        d.end(d.begin(0,128,48000),30);
        TimingAssessment a(d.timebase()); TimingSample sample;
        while(d.drain(sample)) a.observe(sample);
        REQUIRE(a.complete(d.stats()) && a.measuredCallbacks()==1);
    });
    failures += marbls::test::run("real monotonic clock is calibrated off audio", [] {
        auto c=systemTimebase(); REQUIRE(c.numerator && c.denominator);
        auto before=monotonicTicks(); auto after=monotonicTicks();
        REQUIRE(before && after>=before);
    });
    failures += marbls::test::run("concurrent producer and off-audio drain preserve every sample", [] {
        RuntimeDiagnostics d({1,1}); std::atomic<std::uint64_t> consumed{};
        std::thread producer([&] {
            for(std::uint64_t i=0;i<100000;++i) {
                // Pacing is a test-fixture operation outside the diagnostics API.
                while(i-consumed.load(std::memory_order_acquire)>1024) std::this_thread::yield();
                d.end(d.begin(i,128,48000),i+1);
            }
        });
        TimingAssessment a(d.timebase()); TimingSample sample; std::uint64_t count=0;
        while(count<100000) {
            if(d.drain(sample)) { a.observe(sample); consumed.store(++count,std::memory_order_release); }
            else std::this_thread::yield();
        }
        producer.join(); REQUIRE(a.complete(d.stats()));
        auto changed=d.stats(); ++changed.histogram[0]; REQUIRE(!a.complete(changed));
        changed=d.stats(); ++changed.maximum; REQUIRE(!a.complete(changed));
    });
    return failures ? 1 : 0;
}
