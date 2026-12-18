// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>

namespace marbls::ui {
namespace ink {
inline const juce::Colour background{0xff10121e}, panel{0xff1b2033}, raised{0xff252b42};
inline const juce::Colour text{0xfff0eee9}, muted{0xffadb5cc}, line{0xff394158};
inline const juce::Colour mint{0xff6fdfc6}, coral{0xffffa28f}, violet{0xffbf9cf8}, gold{0xffeac58b};
inline const std::array<juce::Colour,3> lanes{coral,mint,violet};
}

class InstrumentStyle final : public juce::LookAndFeel_V4 {
public:
    InstrumentStyle();
    void drawRotarySlider(juce::Graphics&,int,int,int,int,float,float,float,juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&,juce::Button&,const juce::Colour&,bool,bool) override;
    void drawButtonText(juce::Graphics&,juce::TextButton&,bool,bool) override;
    void drawComboBox(juce::Graphics&,int,int,bool,int,int,int,int,juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    juce::Font getTextButtonFont(juce::TextButton&,int) override;
    juce::Label* createSliderTextBox(juce::Slider&) override;
};

class InstrumentPanel final : public juce::Component {
public:
    juce::String title,subtitle;
    juce::Colour accent=ink::mint;
    void paint(juce::Graphics&) override;
};

// Decorative only. Cached paths are rebuilt on resize, never by audio processing.
class GeometryView final : public juce::Component {
public:
    enum class Design { emblem, memory };
    explicit GeometryView(Design=Design::emblem);
    void resized() override;
    void paint(juce::Graphics&) override;
    void setActivity(const std::array<float,3>&,bool animate);
private:
    const Design design;
    juce::Path flower,rim;
    std::array<juce::Path,3> strands,nodes;
    std::array<float,3> activity{};
};
}
