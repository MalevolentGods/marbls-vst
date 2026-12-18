// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "plugin/PluginSession.h"
#include "EditorGestures.h"
#include "pluginterfaces/gui/iplugview.h"
namespace marbls::ui {
Steinberg::IPlugView* makePluginView(std::shared_ptr<plugin::PluginSession>,EditorGestures={});
}
