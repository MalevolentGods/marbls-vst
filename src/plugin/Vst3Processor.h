// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PluginSession.h"
#include "EventObserver.h"
#include "SessionMessage.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
namespace marbls::plugin {
class Vst3Processor final : public Steinberg::Vst::AudioEffect, public IServiceProvider {
public:
    explicit Vst3Processor(sample::ImportOptions={});
    ~Vst3Processor() override;
    static Steinberg::FUnknown* create(void*);
    bool setEventObserver(EventObserver) noexcept;
    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown*) override;
    Steinberg::tresult PLUGIN_API terminate() override;
    Steinberg::tresult PLUGIN_API connect(Steinberg::Vst::IConnectionPoint*) override;
    Steinberg::tresult PLUGIN_API notify(Steinberg::Vst::IMessage*) override;
    Steinberg::tresult PLUGIN_API setBusArrangements(Steinberg::Vst::SpeakerArrangement*,Steinberg::int32,Steinberg::Vst::SpeakerArrangement*,Steinberg::int32) override;
    Steinberg::tresult PLUGIN_API canProcessSampleSize(Steinberg::int32) override;
    Steinberg::tresult PLUGIN_API setupProcessing(Steinberg::Vst::ProcessSetup&) override;
    Steinberg::tresult PLUGIN_API setActive(Steinberg::TBool) override;
    Steinberg::tresult PLUGIN_API setProcessing(Steinberg::TBool) override;
    Steinberg::tresult PLUGIN_API process(Steinberg::Vst::ProcessData&) override;
    Steinberg::uint32 PLUGIN_API getLatencySamples() override;
    Steinberg::uint32 PLUGIN_API getTailSamples() override;
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream*) override;
    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream*) override;
    std::shared_ptr<PluginSession> session() const override{return shared;}
    DEFINE_INTERFACES
        DEF_INTERFACE(IServiceProvider)
    END_DEFINE_INTERFACES(Steinberg::Vst::AudioEffect)
    REFCOUNT_METHODS(Steinberg::Vst::AudioEffect)
private:
#ifdef __APPLE__
    std::shared_ptr<void> pendingDocument;
#endif
    sample::ImportOptions importOptions;
    std::shared_ptr<PluginSession> shared;
    std::unique_ptr<SessionRegistration> registration;
    struct Runtime;std::unique_ptr<Runtime> runtime;
};
}
