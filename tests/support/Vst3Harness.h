// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include <array>
#include <vector>

namespace marbls::test {
struct BoundaryProbe;
// Calls the real SDK interface boundary. Storage/allocation belongs to the host,
// and is prepared before setProcessing/process. Tests may supply parameter/event
// interfaces and context directly through data() without adapter-only shortcuts.
class Vst3Harness {
public:
    explicit Vst3Harness(Steinberg::Vst::IComponent* component);
    Vst3Harness(Steinberg::IPluginFactory& factory, const Steinberg::TUID classId);
    ~Vst3Harness();
    Vst3Harness(const Vst3Harness&) = delete;
    Vst3Harness& operator=(const Vst3Harness&) = delete;
    void prepare(double rate, int maximumFrames, int sampleSize, int processMode=Steinberg::Vst::kRealtime);
    Steinberg::tresult process(int frames);
    void stop();
    void setProbe(BoundaryProbe* probe) noexcept { probe_ = probe; }
    Steinberg::Vst::ProcessData& data() { return processData; }
    Steinberg::Vst::IComponent& component() { return *componentPtr; }
    Steinberg::Vst::IAudioProcessor& processor() { return *processorPtr; }
    float sample32(int channel, int frame) const { return output32.at(channel).at(frame); }
    double sample64(int channel, int frame) const { return output64.at(channel).at(frame); }
private:
    void initialize();
    Steinberg::Vst::HostApplication host;
    Steinberg::IPtr<Steinberg::Vst::IComponent> componentPtr;
    Steinberg::IPtr<Steinberg::Vst::IAudioProcessor> processorPtr;
    std::array<std::vector<float>, 2> output32;
    std::array<std::vector<double>, 2> output64;
    std::array<float*, 2> channels32{};
    std::array<double*, 2> channels64{};
    Steinberg::Vst::AudioBusBuffers bus{};
    Steinberg::Vst::ProcessData processData{};
    int capacity{};
    BoundaryProbe* probe_{}; // Caller owns it through the last instrumented entry.
    std::uint32_t rate_{};
    bool initialized{}, active{}, processing{};
};
} // namespace marbls::test
