// SPDX-License-Identifier: AGPL-3.0-only
// Separate, opt-in, silent diagnostic instrument. Observe only state calls.
#include "pluginterfaces/vst/ivstattributes.h"
#include "pluginterfaces/vst/vstpresetkeys.h"
#include <cstdio>
#include "public.sdk/source/common/pluginview.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "public.sdk/source/vst/vsteditcontroller.h"
#include "pluginterfaces/base/ibstream.h"
#include <algorithm>
#include <cstring>

using namespace Steinberg;
using namespace Steinberg::Vst;

#include "public.sdk/source/main/pluginfactory_constexpr.h"

static DECLARE_UID(processorId, 0xED42D410, 0x2CB14F90, 0xA7CD3205, 0x9B3537E2)
static DECLARE_UID(controllerId, 0x39C83C18, 0x2D714B0C, 0x83DB97D6, 0x22E8150F)

static void observe(IBStream* stream,const char* operation) {
    if(!stream)return;
    FUnknownPtr<IStreamAttributes> attrs(stream);
    auto* list=attrs?attrs->getAttributes():nullptr;
    String128 type{},name{};
    TChar path[4096]{};
    if(attrs)attrs->getFileName(name);
    if(list){
        list->getString(PresetAttributes::kStateType,type,sizeof(type));
        list->getString(PresetAttributes::kFilePathStringType,path,sizeof(path));
    }
    if(auto* out=std::fopen(PROBE_LOG,"a")){
        std::fprintf(out,"%s stream=%d list=%d",operation,attrs?1:0,list?1:0);
        auto field=[&](const char* key,const auto& value){
            std::fprintf(out," %s=",key);
            for(auto c:value){
                if(!c)break;
                if(c>=32 && c<127)std::fputc(c,out);
                else std::fprintf(out,"\\u%04x",unsigned(c));
            }
        };
        field("type",type);field("name",name);field("path",path);
        std::fputc('\n',out);
        std::fclose(out);
    }
}

class Processor final : public AudioEffect {
public:
    Processor() { setControllerClass(controllerId); }
    static FUnknown* create(void*) { return static_cast<IComponent*>(new Processor); }

    tresult PLUGIN_API initialize(FUnknown* context) override {
        auto result = AudioEffect::initialize(context);
        if (result != kResultOk) return result;
        addAudioOutput(STR16("Out"), SpeakerArr::kStereo);
        addEventInput(STR16("Notes"), 16);
        return kResultOk;
    }

    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                          SpeakerArrangement* outputs, int32 numOuts) override {
        if (numIns != 0 || numOuts != 1 || !outputs || outputs[0] != SpeakerArr::kStereo)
            return kResultFalse;
        return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
    }

    tresult PLUGIN_API setProcessing(TBool) override { return kResultOk; }

    tresult PLUGIN_API process(ProcessData& data) override {
        if (data.numOutputs == 0 || data.numSamples == 0) return kResultOk;
        if (!data.outputs || data.symbolicSampleSize != kSample32) return kResultFalse;
        auto& bus = data.outputs[0];
        if (bus.numChannels != 2 || !bus.channelBuffers32) return kResultFalse;
        for (int ch = 0; ch < 2; ++ch)
            if (auto* samples = bus.channelBuffers32[ch])
                std::fill_n(samples, data.numSamples, 0.0f);
        bus.silenceFlags = 3;
        return kResultOk;
    }

    tresult PLUGIN_API getState(IBStream* stream) override {
        observe(stream,"save");
        char bytes[] = "FOLDER01";
        int32 count{};
        return stream && stream->write(bytes, 8, &count) == kResultOk && count == 8
            ? kResultOk : kResultFalse;
    }

    tresult PLUGIN_API setState(IBStream* stream) override {
        observe(stream,"restore");
        char bytes[8];
        int32 count{};
        return stream && stream->read(bytes, 8, &count) == kResultOk && count == 8
            && std::memcmp(bytes, "FOLDER01", 8) == 0 ? kResultOk : kResultFalse;
    }
};

class Controller final : public EditController {
public:
    static FUnknown* create(void*) { return static_cast<IEditController*>(new Controller); }

    tresult PLUGIN_API setComponentState(IBStream* stream) override {
        observe(stream,"controller");
        return kResultOk;
    }
};

BEGIN_FACTORY_DEF("Local Qualification", "", "", 2)
DEF_CLASS(processorId, PClassInfo::kManyInstances, kVstAudioEffectClass, "StatePathProbe", 0,
          "Instrument|Generator", "0.1.0", kVstVersionString, Processor::create, nullptr)
DEF_CLASS(controllerId, PClassInfo::kManyInstances, kVstComponentControllerClass, "StatePathProbe Controller",
          0, "", "0.1.0", kVstVersionString, Controller::create, nullptr)
END_FACTORY
