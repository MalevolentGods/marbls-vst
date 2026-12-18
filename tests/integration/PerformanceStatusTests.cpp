// SPDX-License-Identifier: AGPL-3.0-only
#include "PatternFixture.h"
#include "dsp/OutputStage.h"
#include <atomic>
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
int main(){std::cout<<std::unitbuf;int failures=0;
    failures+=test::run("actual process and setProcessing publish complete timing independently of views",[]{
        test::PatternHost f;test::BoundaryProbe probe;f.host->setProbe(&probe);test::resetGuards();
        const auto before=f.service->timingReport().stats.completed;
        for(unsigned i=0;i<128;++i)f.process(64);
        f.host->stop();REQUIRE(test::guardCounts().clean());f.host->setProbe(nullptr);
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);plugin::TimingReport report;
        do{report=f.service->timingReport();if(report.samplesComplete)break;std::this_thread::sleep_for(std::chrono::milliseconds(1));}while(std::chrono::steady_clock::now()<deadline);
        REQUIRE(report.samplesComplete && report.observed==report.stats.completed && report.stats.completed>=before+129);
        REQUIRE(report.stats.begun==report.stats.completed && report.stats.maximum>0 && report.timebase.numerator && report.timebase.denominator);
        REQUIRE(report.stats.lost==0 && report.stats.invalid==0);
        // Debug/sanitizer timing may miss deadlines. Never turn completeness
        // into a claimed performance pass.
    });
    failures+=test::run("concurrent diagnostic polling cannot lock or allocate on audio",[]{
        test::PatternHost f;std::atomic<bool> finished=false;bool valid=true;
        std::thread reader([&]{std::uint64_t previous=0;while(!finished.load()){auto report=f.service->timingReport();valid &= report.stats.completed>=previous;previous=report.stats.completed;std::this_thread::yield();}});
        test::BoundaryProbe probe;f.host->setProbe(&probe);test::resetGuards();
        for(unsigned i=0;i<512;++i)f.process(64);
        f.host->setProbe(nullptr);finished=true;reader.join();REQUIRE(valid && test::guardCounts().clean());
        REQUIRE(f.service->timingReport().stats.completed>=512);
    });
    failures+=test::run("invalid SDK processing publishes a visible recoverable fault",[]{
        test::PatternHost f;f.process(64);f.host->data().numSamples=65537;
        REQUIRE(f.host->processor().process(f.host->data())!=kResultOk);
        REQUIRE(f.service->editorTelemetry().fault && f.service->editorTelemetry().timingInvalid>0);
        f.host->prepare(48000,65536,kSample64);f.process(64);REQUIRE(!f.service->editorTelemetry().fault);
    });
    failures+=test::run("empty host notifications do not invent an unsupported playback context",[]{
        test::PatternHost f;f.process(64);REQUIRE(!f.service->editorTelemetry().unsupportedContext);
        f.host->data().processContext=nullptr;REQUIRE(f.host->process(0)==kResultOk);
        REQUIRE(!f.service->editorTelemetry().unsupportedContext);
        REQUIRE(f.host->process(64)==kResultOk && f.service->editorTelemetry().unsupportedContext);
        REQUIRE(f.host->process(0)==kResultOk && f.service->editorTelemetry().unsupportedContext);
        f.process(64);REQUIRE(!f.service->editorTelemetry().unsupportedContext);
    });
    failures+=test::run("output safety exposes nonfinite and saturation diagnostics",[]{
        dsp::OutputStage stage;REQUIRE(stage.setGainDb(0) && stage.prepare(48000));
        REQUIRE(!stage.saturationObserved() && !stage.nonfiniteObserved());
        stage.process64({2,-2});REQUIRE(stage.saturationObserved());
        stage.process64({std::numeric_limits<double>::quiet_NaN(),0});REQUIRE(stage.nonfiniteObserved());
    });
    return failures?1:0;
}
