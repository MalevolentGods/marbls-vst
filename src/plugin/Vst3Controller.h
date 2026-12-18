// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PluginSession.h"
#include "SessionMessage.h"
#include "ui/EditorGestures.h"
#include "public.sdk/source/vst/vsteditcontroller.h"
#include "base/source/timer.h"
namespace marbls::plugin {
class Vst3Controller final : public Steinberg::Vst::EditController,public IServiceProvider,private Steinberg::ITimerCallback {
public:
    ~Vst3Controller() override;
    static Steinberg::FUnknown* create(void*);
    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown*) override;
    Steinberg::tresult PLUGIN_API setComponentState(Steinberg::IBStream*) override;
    Steinberg::tresult PLUGIN_API connect(Steinberg::Vst::IConnectionPoint*) override;
    Steinberg::tresult PLUGIN_API disconnect(Steinberg::Vst::IConnectionPoint*) override;
    Steinberg::tresult PLUGIN_API notify(Steinberg::Vst::IMessage*) override;
    Steinberg::IPlugView* PLUGIN_API createView(Steinberg::FIDString) override;
    std::shared_ptr<PluginSession> session() const override{return shared;}
    ui::EditorGestures editorGestures();
    Steinberg::tresult PLUGIN_API setParamNormalized(Steinberg::Vst::ParamID,Steinberg::Vst::ParamValue) override;
    Steinberg::tresult PLUGIN_API terminate() override;
    DEFINE_INTERFACES
        DEF_INTERFACE(IServiceProvider)
    END_DEFINE_INTERFACES(Steinberg::Vst::EditController)
    REFCOUNT_METHODS(Steinberg::Vst::EditController)
private:
    std::shared_ptr<PluginSession> shared;
    SessionToken connection{};
    std::array<bool,parameterCount> gestures{};
    std::uint64_t restoredRequest{};
    bool parameterRefreshPending=false;
    Steinberg::IPtr<Steinberg::Timer> stateTimer;
    std::uint64_t notifiedStateChanges{};
    void onTimer(Steinberg::Timer*) override;
    void notifyStateChange();
    bool beginGesture(ParamId);
    bool performGesture(ParamId,double);
    bool endGesture(ParamId);
    ParameterValues readControls();
    bool resetPattern();
    void notifyParameterRefresh();
};
}
