// SPDX-License-Identifier: AGPL-3.0-only
#include "TestHarness.h"
#include "RealtimeGuards.h"
#include "Vst3Harness.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "pluginterfaces/vst/vstspeaker.h"
#include <algorithm>
#include <iostream>
#include <vector>
using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace marbls::test;
using namespace marbls::plugin;
namespace {
class EmptyEntry final : public AudioEffect {
public:
    tresult PLUGIN_API initialize(FUnknown* c) override {
        auto r=AudioEffect::initialize(c); if(r==kResultOk) addAudioOutput(STR16("Empty timing fixture"),SpeakerArr::kStereo); return r;
    }
    tresult PLUGIN_API process(ProcessData&) override { asm volatile("" ::: "memory"); return kResultOk; }
    tresult PLUGIN_API setProcessing(TBool) override { return kResultOk; }
};
void distribution(const char* key,std::vector<std::uint64_t>& ticks,Timebase clock) {
    std::sort(ticks.begin(),ticks.end());
    auto ns=[&](std::uint64_t n){ return double(n)*clock.numerator/clock.denominator; };
    std::cout << '"' << key << "\":{\"samples\":" << ticks.size()
        << ",\"min_ns\":" << ns(ticks.front()) << ",\"median_ns\":" << ns(ticks[ticks.size()/2])
        << ",\"p99_ns\":" << ns(ticks[ticks.size()*99/100]) << ",\"max_ns\":" << ns(ticks.back()) << '}';
}
}
int main() {
    auto clock=systemTimebase(); auto processor=owned(new EmptyEntry); Vst3Harness host(processor);
    host.prepare(48000,128,kSample32); constexpr std::size_t n=100000;
    std::vector<std::uint64_t> timer(n),plain(n),instrumented(n),inner; inner.reserve(n);
    for(std::size_t i=0;i<n;++i) { auto a=monotonicTicks(); timer[i]=monotonicTicks()-a; }
    for(std::size_t i=0;i<n;++i) { auto a=monotonicTicks(); auto r=host.process(128); plain[i]=monotonicTicks()-a; REQUIRE(r==kResultOk); }
    RuntimeDiagnostics diagnostics(clock); BoundaryProbe probe{&diagnostics,monotonicTicks,true};
    host.setProbe(&probe); resetGuards(); TimingAssessment assessment(clock); TimingSample sample;
    for(std::size_t i=0;i<n;++i) {
        auto a=monotonicTicks(); auto r=host.process(128); instrumented[i]=monotonicTicks()-a; REQUIRE(r==kResultOk);
        if(i%512==511) while(diagnostics.drain(sample)) { assessment.observe(sample); inner.push_back(sample.ticks); }
    }
    while(diagnostics.drain(sample)) { assessment.observe(sample); inner.push_back(sample.ticks); }
    host.setProbe(nullptr); auto counts=guardCounts(); auto stats=diagnostics.stats();
    REQUIRE(counts.clean() && counts.entries==n && stats.begun==n && stats.completed==n);
    REQUIRE(!stats.lost && !stats.invalid && inner.size()==n);
    // Pair before distribution() sorts either input. This includes harness/guard
    // work as well as end-record publication; it is not a native overhead bound.
    std::vector<std::uint64_t> outside(n);
    for(std::size_t i=0;i<n;++i) {
        REQUIRE(instrumented[i]>=inner[i]);
        outside[i]=instrumented[i]-inner[i];
    }
    const auto outsideMaximum=*std::max_element(outside.begin(),outside.end());
    std::cout << "{\"schema\":1,\"fixture\":\"empty direct SDK entry; not product performance\","
        << "\"build\":\"" << MARBLS_MEASUREMENT_BUILD << "\",\"sanitizer\":\"" << MARBLS_MEASUREMENT_SANITIZER
        << "\",\"clock_numerator\":" << clock.numerator << ",\"clock_denominator\":" << clock.denominator << ',';
    distribution("timer_pair",timer,clock); std::cout << ',';
    distribution("unprobed_full_harness_call",plain,clock); std::cout << ',';
    distribution("probed_full_harness_call",instrumented,clock); std::cout << ',';
    distribution("probed_sdk_entry",inner,clock); std::cout << ',';
    distribution("outside_internal_timer",outside,clock);
    std::cout << ",\"outside_internal_timer_max_ticks\":" << outsideMaximum
        << ",\"paired_samples\":" << n << ",\"native_acceptance\":false";
    std::cout << ",\"guard_entries\":" << counts.entries << ",\"guard_exits\":" << counts.exits
        << ",\"lost_records\":" << stats.lost << ",\"fixture_below_quarter_deadline\":"
        << (assessment.complete(stats)?"true":"false") << "}\n";
}
