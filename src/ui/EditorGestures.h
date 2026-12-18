// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "plugin/Parameters.h"
#include <functional>
namespace marbls::ui {
struct EditorGestures {
    std::function<bool(plugin::ParamId)> begin,end;
    std::function<bool(plugin::ParamId,double)> perform;
    std::function<plugin::ParameterValues()> read;
    std::function<bool()> resetPattern;
};
}
