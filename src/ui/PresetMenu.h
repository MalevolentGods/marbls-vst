// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <future>
#include <vector>

namespace marbls::ui {
class PresetButton final : public juce::TextButton {
public:
    using juce::TextButton::TextButton;
    void awaitMenu();
    bool takeMenuRequest();
    bool keyPressed(const juce::KeyPress&) override;
    void focusLost(FocusChangeType) override;
private:
    bool pending=false;
};

struct UserLibrary {
    juce::File folder;
    std::vector<juce::File> files;
    juce::String error;
    juce::File abletonRoot,detectedRoot;
    bool connected=false;
    std::vector<juce::File> abletonFiles;
    void discover(const juce::File& root,const juce::File& defaultRoot);
    static UserLibrary scan(const juce::File&);
    juce::PopupMenu menuFor(const juce::String& current) const;
    static bool validName(const juce::String&);
};
}
