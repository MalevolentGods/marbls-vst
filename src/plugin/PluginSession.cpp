// SPDX-License-Identifier: AGPL-3.0-only
#include "platform/Random.h"
#include "PluginSessionInternal.h"
#include "platform/LibraryLocation.h"
#include "control/MarblesEngine.h"
#include "control/BeatScheduler.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
namespace marbls::plugin {
DEF_CLASS_IID(IServiceProvider)
namespace {
state::PatchState initialPatch(){
    state::PatchState patch;auto seed=platform::randomSeed();
    patch.working.latestSeed=seed;patch.working.seedSequence=(std::uint64_t(seed)<<1)|1;
    control::MarblesEngine engine;engine.init(seed);control::EngineSnapshot snapshot;engine.save(snapshot);
    patch.working.engine.size=snapshot.size;std::copy_n(snapshot.bytes.begin(),snapshot.size,patch.working.engine.bytes.begin());
    patch.working.initialRestart=patch.working.engine;
    patch.working.beat.random=patch.working.initialBeat=control::BeatScheduler::seeds(seed);
    for(std::size_t i=0;i<parameterCount;++i)patch.working.bridge.automationEndpoints[i]=*toNormalized(parameters()[i].id,patch.controls.values[i]);
    return patch;
}
}
PluginSession::Impl::Impl(sample::ImportOptions options):initial(initialPatch()),coordinator(initial),importer(assets,coordinator,options){
    try{worker=std::thread([this]{run();});monitor=std::thread([this]{monitorTiming();});}
    catch(...){shutdown();throw;}
}
PluginSession::Impl::~Impl(){shutdown();}
void PluginSession::Impl::run() noexcept {
    assets.bindWorker();
    while(!closing.load(std::memory_order_acquire)){
        importer.work();coordinator.refreshPending();assets.reclaim();
        std::unique_lock lock(wakeMutex);wake.wait_for(lock,std::chrono::milliseconds(5));
    }
    importer.work(); // Cancel any pending/in-flight job before disposing its assets.
    assets.discardAfterQuiescence();
}
void PluginSession::Impl::drainTiming() noexcept {
    std::lock_guard lock(timingMutex);TimingSample sample;
    for(unsigned i=0;i<RuntimeDiagnostics::capacity && diagnostics.drain(sample);++i)timingAssessment.observe(sample);
}
void PluginSession::Impl::monitorTiming() noexcept {
    // Independent of decode/file operations and editor lifetime. The producer
    // never wakes, locks or waits for this consumer; overflow remains visible.
    while(!closing.load(std::memory_order_acquire)){
        drainTiming();std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    drainTiming(); // Shutdown occurs only after host-established audio quiescence.
}
void PluginSession::Impl::shutdown() noexcept {
    std::lock_guard shutdownLock(shutdownMutex);
    {std::lock_guard lock(admission);
        if(!closing.exchange(true,std::memory_order_acq_rel))importer.cancel(importer.telemetry().request);
    }
    wake.notify_all();if(worker.joinable())worker.join();if(monitor.joinable())monitor.join();
}
PluginSession::PluginSession(sample::ImportOptions options){
    if(!options.libraryRoot)options.libraryRoot=platform::configuredLibraryRoot;
#ifdef _WIN32
    if(!options.projectRoot)options.projectRoot=platform::configuredProjectRoot;
#endif
    impl=std::make_unique<Impl>(options);
}
PluginSession::~PluginSession()=default;
std::uint64_t PluginSession::requestImport(std::string_view path){
    std::lock_guard lock(impl->admission);if(impl->closing.load(std::memory_order_acquire))return 0;
    auto request=impl->importer.request(path);if(request)impl->wake.notify_one();return request;
}
std::uint64_t PluginSession::requestRelink(std::string_view path){
    std::lock_guard lock(impl->admission);if(impl->closing.load(std::memory_order_acquire))return 0;
    const auto request=impl->importer.requestRelink(path);if(request)impl->wake.notify_one();return request;
}
PluginSession::ProjectRecovery PluginSession::recoverProject(std::uint64_t restoreRequest,std::string_view root){
    std::unique_lock lock(impl->admission,std::try_to_lock);
    if(!lock)return ProjectRecovery::Busy;
    if(impl->closing.load(std::memory_order_acquire))return ProjectRecovery::Rejected;
    const auto status=impl->importer.telemetry();
    if(status.request!=restoreRequest || status.operation!=sample::MediaOperation::Restore ||
       status.stage!=sample::ImportStage::Ready || status.availability!=sample::MediaAvailability::Missing)return ProjectRecovery::Rejected;
    if(!impl->importer.requestProjectFolder(root,true))return ProjectRecovery::Rejected;
    impl->wake.notify_one();return ProjectRecovery::Queued;
}
bool PluginSession::cancelImport(std::uint64_t request) noexcept {
    std::lock_guard lock(impl->admission);if(impl->closing.load(std::memory_order_acquire))return false;
    auto cancelled=impl->importer.cancel(request);impl->wake.notify_one();return cancelled;
}
std::uint64_t PluginSession::requestMedia(sample::MediaOperation operation,std::string_view path){
    std::lock_guard lock(impl->admission);if(impl->closing.load(std::memory_order_acquire))return 0;
    const auto request=impl->importer.requestMedia(operation,path);if(request)impl->wake.notify_one();return request;
}
bool PluginSession::confirmOverwrite(std::uint64_t request,bool confirmed){
    std::lock_guard lock(impl->admission);if(impl->closing.load(std::memory_order_acquire))return false;
    const bool accepted=impl->importer.confirmOverwrite(request,confirmed);if(accepted)impl->wake.notify_one();return accepted;
}
sample::ImportTelemetry PluginSession::importStatus() const{return impl->importer.telemetry();}
sample::SamplePreview PluginSession::preview() const{return impl->importer.preview();}
EditorTelemetry PluginSession::editorTelemetry() const{
    std::lock_guard lock(impl->displayMutex);
    if(auto latest=impl->displaySlots.acquireLatest()){
        impl->displayCache=*latest->value;impl->displaySlots.release(latest->handle);
    }
    auto result=impl->displayCache;const auto timing=timingReport();
    result.timingLost=timing.stats.lost;result.timingInvalid=timing.stats.invalid;result.deadlineMisses=timing.missedDeadlines;
    return result;
}
TimingReport PluginSession::timingReport() const {
    std::lock_guard lock(impl->timingMutex);TimingReport result;
    result.stats=impl->diagnostics.stats();result.timebase=impl->diagnostics.timebase();
    result.observed=impl->timingAssessment.observedSamples();result.missedDeadlines=impl->timingAssessment.deadlineFailures();
    result.samplesComplete=impl->timingAssessment.samplesComplete(result.stats);result.deadlinePassed=impl->timingAssessment.complete(result.stats);return result;
}
void PluginSession::panic() noexcept{impl->safety.request(state::Safety::Panic);}
bool PluginSession::audition(unsigned slice){
    std::lock_guard lock(impl->admission);if(impl->closing.load(std::memory_order_acquire))return false;
    auto display=editorTelemetry();if(display.playing || display.midiVoices || display.fault || display.suspended)return false;
    return impl->coordinator.auditionIntent(slice).status==state::AcceptStatus::Accepted;
}
state::Accepted PluginSession::setRegion(state::Region region){
    std::lock_guard lock(impl->admission);if(impl->closing.load(std::memory_order_acquire))return {};
    return impl->trackStateChange(impl->coordinator.setRegion(region));
}
state::Accepted PluginSession::setSliceCount(unsigned count){
    std::lock_guard lock(impl->admission);if(impl->closing.load(std::memory_order_acquire))return {};
    return impl->trackStateChange(impl->coordinator.setSliceCount(count));
}
state::Accepted PluginSession::moveBoundary(unsigned index,std::uint64_t frame){
    std::lock_guard lock(impl->admission);if(impl->closing.load(std::memory_order_acquire))return {};
    return impl->trackStateChange(impl->coordinator.moveBoundary(index,frame));
}
unsigned PluginSession::assetCount() const noexcept{return impl->assets.assetCount();}
state::Accepted PluginSession::capturePattern(){
    std::lock_guard lock(impl->admission);if(impl->closing.load(std::memory_order_acquire))return {};
    return impl->trackStateChange(editorTelemetry().playing?impl->coordinator.captureIntent():impl->coordinator.captureStopped());
}
state::Accepted PluginSession::resetToCapture(){
    std::lock_guard lock(impl->admission);if(impl->closing.load(std::memory_order_acquire))return {};
    return impl->trackStateChange(impl->coordinator.resetToCapture());
}
state::Accepted PluginSession::newPattern(){
    std::lock_guard lock(impl->admission);if(impl->closing.load(std::memory_order_acquire))return {};
    return impl->trackStateChange(impl->coordinator.newPattern());
}
PatternStatus PluginSession::patternStatus() const{
    state::PatchState value;if(!impl->coordinator.saveValues(value))return {};
    PatternStatus result;result.presetName=value.presetName;result.available=value.captured.present;result.revision=value.captured.revision;
    result.workingChanged=result.available && (value.controls!=value.captured.controls || value.region!=value.captured.region ||
        value.slices!=value.captured.slices || value.working.engine!=value.captured.restart || value.working.seedSequence!=value.captured.seedSequence ||
        value.working.actionOrdinal!=value.captured.actionOrdinal || value.working.latestSeed!=value.captured.latestSeed);
    for(unsigned i=0;i<value.pendingIntentCount;++i)if(value.pendingIntents[i].kind==state::IntentKind::Capture){result.pending=true;result.revision=value.pendingIntents[i].revision;}
    return result;
}
ParameterValues PluginSession::currentControls() const{
    state::PatchState value;return impl->coordinator.saveValues(value)?value.controls:defaultParameters();
}
std::uint64_t PluginSession::stateChangeCount() const noexcept {
    return impl->editorStateChanges.load(std::memory_order_acquire)+impl->importer.stateChangeCount();
}
state::Accepted PluginSession::edit(ParamId id,double physical){
    std::lock_guard lock(impl->admission);if(impl->closing.load(std::memory_order_acquire))return {};
    return impl->coordinator.edit(id,physical);
}
}
