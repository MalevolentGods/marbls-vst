// SPDX-License-Identifier: AGPL-3.0-only
#include "Vst3Controller.h"
#include "ui/PluginView.h"
#include "SessionMessage.h"
#include "StateStream.h"
#include "pluginterfaces/base/ustring.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <chrono>
namespace marbls::plugin {
using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
ParameterInfo infoFor(const plugin::Parameter& descriptor){
    ParameterInfo info{};info.id=descriptor.id;char title[64]{};
    if(descriptor.id>=0x300)std::snprintf(title,sizeof(title),"Lane %u %.*s",1+(descriptor.id-0x300)/0x20,int(descriptor.title.size()),descriptor.title.data());
    else std::snprintf(title,sizeof(title),"%.*s",int(descriptor.title.size()),descriptor.title.data());
    UString(info.title,128).fromAscii(title);UString(info.shortTitle,128).fromAscii(title);
    char unit[32]{};std::snprintf(unit,sizeof(unit),"%.*s",int(descriptor.unit.size()),descriptor.unit.data());UString(info.units,128).fromAscii(unit);
    info.stepCount=descriptor.choiceCount?descriptor.choiceCount-1:0;info.defaultNormalizedValue=*toNormalized(descriptor.id,descriptor.defaultValue);
    info.flags=ParameterInfo::kCanAutomate|(descriptor.bypass?ParameterInfo::kIsBypass:0);return info;
}
class HostParameter final : public Steinberg::Vst::Parameter {
    const plugin::Parameter& descriptor;
public:
    explicit HostParameter(const plugin::Parameter& p):Steinberg::Vst::Parameter(infoFor(p)),descriptor(p){}
    ParamValue toPlain(ParamValue value) const override{return plugin::toPhysical(descriptor.id,value).value_or(descriptor.defaultValue);}
    ParamValue toNormalized(ParamValue value) const override{return plugin::toNormalized(descriptor.id,value).value_or(info.defaultNormalizedValue);}
    void toString(ParamValue value,String128 string) const override{
        const auto physical=toPlain(value);char text[128]{};
        if(descriptor.choiceCount){for(unsigned i=0;i<descriptor.choiceCount;++i)if(descriptor.choiceValues[i]==physical){
            std::snprintf(text,sizeof(text),"%.*s",int(descriptor.choices[i].size()),descriptor.choices[i].data());break;}}
        else std::snprintf(text,sizeof(text),"%.3f",physical);
        UString(string,128).fromAscii(text);
    }
};
}
FUnknown* Vst3Controller::create(void*){try{return static_cast<IEditController*>(new Vst3Controller);}catch(...){return nullptr;}}
Vst3Controller::~Vst3Controller(){stateTimer.reset();}
tresult PLUGIN_API Vst3Controller::initialize(FUnknown* context){try{
    auto result=EditController::initialize(context);if(result!=kResultOk)return result;
    for(const auto& descriptor:plugin::parameters())parameters.addParameter(new HostParameter(descriptor));return kResultOk;
}catch(...){return kOutOfMemory;}}
tresult PLUGIN_API Vst3Controller::setComponentState(IBStream* stream){try{
    if(!stream)return kInvalidArgument;
    const auto started=std::chrono::steady_clock::now();auto patch=std::make_unique<state::PatchState>();
    if(!readStateStream(*stream,*patch,[&]{return std::chrono::steady_clock::now()-started>=std::chrono::seconds(30);}))return kResultFalse;
    // Host restoration already owns processor state. Update only controller
    // values, without editor polling or duplicate processor commands.
    for(std::size_t i=0;i<parameterCount;++i){const auto id=plugin::parameters()[i].id;
        endGesture(id);setParamNormalized(id,*toNormalized(id,patch->controls.values[i]));
    }
    parameterRefreshPending=false;
    if(shared){restoredRequest=shared->preview().restoredRequest;notifiedStateChanges=shared->stateChangeCount();}
    return kResultOk;
}catch(...){return kResultFalse;}}
tresult PLUGIN_API Vst3Controller::connect(IConnectionPoint* other){try{
    if(!other || getPeer())return kResultFalse;
    connection=newSessionToken();auto result=EditController::connect(other);
    if(result==kResultOk)requestSession(*this,connection);return result;
}catch(...){return kResultFalse;}}
tresult PLUGIN_API Vst3Controller::notify(IMessage* message){try{
    if(message && message->getMessageID() && std::strcmp(message->getMessageID(),sessionReady)==0){
        return getPeer()&&!shared?requestSession(*this,connection):kResultFalse;
    }
    if(message && message->getMessageID() && std::strcmp(message->getMessageID(),sessionReply)==0){
        SessionToken reply{},service{};
        if(!getPeer() || !readSessionToken(message,connectionTokenKey,reply) || reply!=connection ||
           !readSessionToken(message,serviceTokenKey,service))return kInvalidArgument;
        auto attached=resolveSession(service);if(!attached)return kResultFalse;shared=std::move(attached);
        stateTimer=owned(Timer::create(this,1000/30));return kResultOk;
    }
    return EditController::notify(message);
}catch(...){return kResultFalse;}}
tresult PLUGIN_API Vst3Controller::disconnect(IConnectionPoint* other){
    if(other!=getPeer())return kResultFalse;
    stateTimer.reset();notifiedStateChanges=0;
    for(const auto& p:plugin::parameters())endGesture(p.id);parameterRefreshPending=false;restoredRequest=0;shared.reset();connection={};return EditController::disconnect(other);
}
tresult PLUGIN_API Vst3Controller::terminate(){
    stateTimer.reset();notifiedStateChanges=0;
    for(const auto& p:plugin::parameters())endGesture(p.id);parameterRefreshPending=false;restoredRequest=0;shared.reset();connection={};return EditController::terminate();
}
tresult PLUGIN_API Vst3Controller::setParamNormalized(ParamID id,ParamValue value){
    if(!toPhysical(id,value))return kInvalidArgument;return EditController::setParamNormalized(id,value);
}
bool Vst3Controller::beginGesture(ParamId id){
    auto index=parameterIndex(id);if(!shared || !index || gestures[*index] || beginEdit(id)!=kResultOk)return false;
    gestures[*index]=true;return true;
}
bool Vst3Controller::performGesture(ParamId id,double value){
    auto index=parameterIndex(id);auto normalized=toNormalized(id,value);
    if(!shared || !index || !gestures[*index] || !normalized)return false;
    const auto accepted=shared->edit(id,value);if(accepted.status!=state::AcceptStatus::Accepted)return false;
    setParamNormalized(id,*normalized);performEdit(id,*normalized);return true;
}
bool Vst3Controller::endGesture(ParamId id){
    auto index=parameterIndex(id);if(!index || !gestures[*index])return false;
    gestures[*index]=false;endEdit(id);return true;
}
void Vst3Controller::notifyParameterRefresh(){
    if(parameterRefreshPending && componentHandler && componentHandler->restartComponent(kParamValuesChanged)==kResultOk)parameterRefreshPending=false;
}
void Vst3Controller::onTimer(Timer*){try{
    // The pinned SDK dispatches this on the main run loop, even with no editor.
    IPtr<Vst3Controller> keep(this);notifyStateChange();
}catch(...){/* Retain the unacknowledged sequence for a later UI tick. */}}
void Vst3Controller::notifyStateChange(){
    auto session=shared;if(!session || !componentHandler2)return;
    const auto changes=session->stateChangeCount();
    // Only accepted interactive changes advance this sequence. Never clear the
    // host's dirty state, synthesize automation, or call the host from a worker.
    if(changes!=notifiedStateChanges && setDirty(true)==kResultOk && shared==session)notifiedStateChanges=changes;
}
bool Vst3Controller::resetPattern(){
    if(!shared)return false;
    const auto accepted=shared->resetToCapture();if(accepted.status!=state::AcceptStatus::Accepted)return false;
    const auto values=shared->currentControls();bool changed=false;
    for(std::size_t i=0;i<parameterCount;++i){const auto id=plugin::parameters()[i].id;endGesture(id);
        const auto value=*toNormalized(id,values.values[i]);changed|=getParamNormalized(id)!=value;
        setParamNormalized(id,value);
    }
    // SDK bulk value invalidation makes the host fetch every restored value.
    // It is issued only by controller/UI actions, never the audio callback, and
    // can be retried without accepting the musical Reset a second time.
    parameterRefreshPending|=changed;notifyParameterRefresh();return true;
}
ParameterValues Vst3Controller::readControls(){
    if(shared){
        const auto media=shared->preview();
        if(media.restoredRequest!=restoredRequest){
            restoredRequest=media.restoredRequest;
            for(const auto& parameter:plugin::parameters())endGesture(parameter.id);
            parameterRefreshPending=true;
        }
        // The desired coordinator includes pending edits and the current state
        // owner's snapshots. Old audio telemetry cannot overwrite a new load.
        const auto values=shared->currentControls();
        for(std::size_t i=0;i<parameterCount;++i)if(!gestures[i])setParamNormalized(plugin::parameters()[i].id,*toNormalized(plugin::parameters()[i].id,values.values[i]));
    }
    notifyParameterRefresh();notifyStateChange();
    auto result=defaultParameters();for(std::size_t i=0;i<parameterCount;++i)result.values[i]=*toPhysical(plugin::parameters()[i].id,getParamNormalized(plugin::parameters()[i].id));return result;
}
ui::EditorGestures Vst3Controller::editorGestures(){
    IPtr<Vst3Controller> keep(this);ui::EditorGestures actions;
    actions.begin=[keep](ParamId id){return keep->beginGesture(id);};actions.perform=[keep](ParamId id,double value){return keep->performGesture(id,value);};
    actions.end=[keep](ParamId id){return keep->endGesture(id);};actions.read=[keep]{return keep->readControls();};actions.resetPattern=[keep]{return keep->resetPattern();};return actions;
}
IPlugView* PLUGIN_API Vst3Controller::createView(FIDString type){try{
    return type && std::strcmp(type,ViewType::kEditor)==0?ui::makePluginView(shared,editorGestures()):nullptr;
}catch(...){return nullptr;}}
}
