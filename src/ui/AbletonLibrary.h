// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_core/juce_core.h>

namespace marbls::ui {
// No host preference parsing. Persist only a directory explicitly enabled
// in MARBLS, outside the library so each computer has its own mapping.
struct AbletonLibrary {
    juce::File preference;
    static juce::File preferenceFile();
#ifdef _WIN32
    static juce::File projectPreference();
    static bool rememberProject(const juce::File&);
#endif
    static juce::File defaultRoot();
    juce::File read() const;
    bool choose(const juce::File&) const;
    static bool available(const juce::File&);
};
}
