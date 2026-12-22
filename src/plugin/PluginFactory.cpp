// SPDX-License-Identifier: AGPL-3.0-only
#include "Vst3Processor.h"
#include "Vst3Controller.h"
#include "PluginIds.h"
#include "public.sdk/source/main/pluginfactory_constexpr.h"
using namespace Steinberg;using namespace Steinberg::Vst;
using namespace marbls::plugin;
static DECLARE_UID(processorClass,processorUid[0],processorUid[1],processorUid[2],processorUid[3])
static DECLARE_UID(controllerClass,controllerUid[0],controllerUid[1],controllerUid[2],controllerUid[3])
BEGIN_FACTORY_DEF("Malevolent Gods","","",2)
DEF_CLASS(processorClass,PClassInfo::kManyInstances,kVstAudioEffectClass,"MARBLS",0,"Instrument|Generator","0.2.1",kVstVersionString,Vst3Processor::create,nullptr)
DEF_CLASS(controllerClass,PClassInfo::kManyInstances,kVstComponentControllerClass,"MARBLS Controller",0,"","0.2.1",kVstVersionString,Vst3Controller::create,nullptr)
END_FACTORY
