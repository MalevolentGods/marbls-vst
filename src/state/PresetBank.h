// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PatchState.h"

namespace marbls::state {
enum class Demo : unsigned { Chord, Pluck, Voice, Drums };
inline constexpr std::array<std::string_view,4> demoLocations{
    "/MARBLS/v1/Chord.wav", "/MARBLS/v1/Pluck.wav",
    "/MARBLS/v1/Voice.wav", "/MARBLS/v1/Drums.wav"
};
std::optional<Demo> findDemo(std::string_view location) noexcept;
std::string_view demoAudio(Demo) noexcept;
struct PresetSettings {
    Demo demo{};
    unsigned slices{};
    plugin::ParameterValues controls=plugin::defaultParameters();
    Text<256> label;
};
struct FactoryPreset {
    std::string_view name;
    PresetSettings settings;
};
std::span<const FactoryPreset> factoryPresets();
}
