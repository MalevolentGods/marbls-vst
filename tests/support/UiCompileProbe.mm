// SPDX-License-Identifier: AGPL-3.0-only
#include "TestHarness.h"
#include <juce_gui_basics/juce_gui_basics.h>
int main() {
    return marbls::test::run("JUCE UI linkage only", [] {
        juce::Rectangle<int> bounds(0, 0, 640, 480);
        REQUIRE(bounds.contains(320, 240));
        REQUIRE(!bounds.contains(640, 480));
    });
}
