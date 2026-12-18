// SPDX-License-Identifier: AGPL-3.0-only
#include "TestHarness.h"
#include "Vst3Harness.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "pluginterfaces/vst/vstspeaker.h"
#include <algorithm>
using namespace Steinberg;
using namespace Steinberg::Vst;
// Test fixture only. This is not the MARBLS processor or a playable build.
class ProbeProcessor final : public AudioEffect {
public:
    int calls{};
    bool processing{};
    tresult PLUGIN_API initialize(FUnknown* context) override {
        auto result = AudioEffect::initialize(context);
        if (result != kResultOk) return result;
        addAudioOutput(STR16("Probe"), SpeakerArr::kStereo);
        addEventInput(STR16("Probe events"));
        return kResultOk;
    }
    tresult PLUGIN_API canProcessSampleSize(int32 size) override {
        return size == kSample32 || size == kSample64 ? kResultTrue : kResultFalse;
    }
    tresult PLUGIN_API setProcessing(TBool state) override {
        processing = state;
        return kResultOk;
    }
    tresult PLUGIN_API process(ProcessData& data) override {
        if (!processing) return kNotInitialized;
        ++calls;
        for (int channel = 0; channel < 2; ++channel) {
            if (data.symbolicSampleSize == kSample32)
                std::fill_n(data.outputs[0].channelBuffers32[channel], data.numSamples, 0.25f);
            else std::fill_n(data.outputs[0].channelBuffers64[channel], data.numSamples, 0.5);
        }
        return kResultOk;
    }
};
int main() {
    return marbls::test::run("direct SDK harness", [] {
        auto probe = owned(new ProbeProcessor);
        marbls::test::Vst3Harness host(probe);
        REQUIRE(host.component().getBusCount(kAudio, kInput) == 0);
        REQUIRE(host.component().getBusCount(kAudio, kOutput) == 1);
        REQUIRE(host.component().getBusCount(kEvent, kInput) == 1);
        REQUIRE(host.component().getBusCount(kEvent, kOutput) == 0);
        for (double rate : {44100., 48000., 88200., 96000., 176400., 192000.}) {
            for (int size : {kSample32, kSample64}) {
                host.prepare(rate, 65536, size);
                for (int frames : {0, 1, 7, 64, 128, 257, 512, 1024, 4096, 65536}) {
                    REQUIRE(host.process(frames) == kResultOk);
                    if (frames && size == kSample32) REQUIRE(host.sample32(1, frames - 1) == .25f);
                    if (frames && size == kSample64) REQUIRE(host.sample64(1, frames - 1) == .5);
                }
                host.stop();
            }
        }
        REQUIRE(probe->calls == 120);
    });
}
