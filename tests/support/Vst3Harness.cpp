// SPDX-License-Identifier: AGPL-3.0-only
#include "Vst3Harness.h"
#include "TestHarness.h"
#include "RealtimeGuards.h"
#include "pluginterfaces/vst/vstspeaker.h"

namespace marbls::test {
using namespace Steinberg;
using namespace Steinberg::Vst;
Vst3Harness::Vst3Harness(IComponent* component) : componentPtr(component) { initialize(); }
Vst3Harness::Vst3Harness(IPluginFactory& factory, const TUID classId) {
    IComponent* component = nullptr;
    REQUIRE(factory.createInstance(classId, IComponent::iid,
                                   reinterpret_cast<void**>(&component)) == kResultOk);
    componentPtr = owned(component);
    initialize();
}
void Vst3Harness::initialize() {
    REQUIRE(componentPtr);
    IAudioProcessor* processor = nullptr;
    REQUIRE(componentPtr->queryInterface(IAudioProcessor::iid,
                                          reinterpret_cast<void**>(&processor)) == kResultOk);
    processorPtr = owned(processor);
    REQUIRE(componentPtr->initialize(&host) == kResultOk);
    initialized = true;
}
Vst3Harness::~Vst3Harness() {
    if (processing) {
        SdkEntryScope entry(probe_,plugin::EntryKind::SetProcessing,0,rate_);
        processorPtr->setProcessing(false);
    }
    if (active) componentPtr->setActive(false);
    if (initialized) componentPtr->terminate();
}
void Vst3Harness::stop() {
    if (processing) {
        tresult result;
        { SdkEntryScope entry(probe_,plugin::EntryKind::SetProcessing,0,rate_);
          result=processorPtr->setProcessing(false); }
        REQUIRE(result == kResultOk);
        processing = false;
    }
    if (active) {
        REQUIRE(componentPtr->setActive(false) == kResultOk);
        active = false;
    }
}
void Vst3Harness::prepare(double rate, int maximumFrames, int sampleSize,int processMode) {
    REQUIRE(maximumFrames > 0 && maximumFrames <= 65536);
    REQUIRE(sampleSize == kSample32 || sampleSize == kSample64);
    stop();
    SpeakerArrangement stereo = SpeakerArr::kStereo;
    REQUIRE(processorPtr->setBusArrangements(nullptr, 0, &stereo, 1) == kResultOk);
    REQUIRE(processorPtr->canProcessSampleSize(sampleSize) == kResultTrue);
    ProcessSetup setup{processMode, sampleSize, maximumFrames, rate};
    REQUIRE(processorPtr->setupProcessing(setup) == kResultOk);
    rate_ = static_cast<std::uint32_t>(rate);
    capacity = maximumFrames;
    for (int channel = 0; channel < 2; ++channel) {
        output32[channel].assign(capacity, 0);
        output64[channel].assign(capacity, 0);
        channels32[channel] = output32[channel].data();
        channels64[channel] = output64[channel].data();
    }
    bus = {};
    bus.numChannels = 2;
    if (sampleSize == kSample32) bus.channelBuffers32 = channels32.data();
    else bus.channelBuffers64 = channels64.data();
    processData = {};
    processData.processMode = processMode;
    processData.symbolicSampleSize = sampleSize;
    processData.numOutputs = 1;
    processData.outputs = &bus;
    REQUIRE(componentPtr->activateBus(kAudio, kOutput, 0, true) == kResultOk);
    REQUIRE(componentPtr->setActive(true) == kResultOk);
    active = true;
    tresult result;
    { SdkEntryScope entry(probe_,plugin::EntryKind::SetProcessing,0,rate_);
      result=processorPtr->setProcessing(true); }
    REQUIRE(result == kResultOk);
    processing = true;
}
tresult Vst3Harness::process(int frames) {
    REQUIRE(processing && frames >= 0 && frames <= capacity);
    processData.numSamples = frames;
    SdkEntryScope entry(probe_,plugin::EntryKind::Process,static_cast<std::uint32_t>(frames),rate_);
    return processorPtr->process(processData);
}
} // namespace marbls::test
