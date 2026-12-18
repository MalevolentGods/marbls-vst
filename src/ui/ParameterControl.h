// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "InstrumentStyle.h"
#include "plugin/Parameters.h"

namespace marbls::ui {
class FineSlider final : public juce::Slider {
public:
    void mouseDown(const juce::MouseEvent& e) override{last=virtualPosition=e.position;juce::Slider::mouseDown(e);}
    void mouseDrag(const juce::MouseEvent& e) override{
        virtualPosition+=(e.position-last)*(e.mods.isShiftDown()?.1f:1.f);last=e.position;
        juce::Slider::mouseDrag(e.withNewPosition(virtualPosition));
    }
private:
    juce::Point<float> last,virtualPosition;
};
class ParameterControl final : public juce::Component {
public:
    static constexpr int dejaVuLabelLift=5;
    explicit ParameterControl(const plugin::Parameter&);
    juce::Component* widget();
    void setValue(double);
    void setCompact(bool);
    void resized() override;
    void focusOfChildComponentChanged(FocusChangeType) override;
    juce::Label label;
    FineSlider slider;
    juce::ComboBox choice;
    const plugin::Parameter& descriptor;
    juce::String help;
private:
    bool compact=false;
};
}
