// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "plugin/EditorTelemetry.h"
#include <juce_gui_basics/juce_gui_basics.h>
namespace marbls::ui {
class WaveformView final : public juce::Component {
public:
    WaveformView(const sample::SamplePreview& s,const plugin::EditorTelemetry& r):sample(s),runtime(r){setComponentID("waveform");}
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    std::function<bool(state::Region)> regionChanged;
    std::function<bool(unsigned,std::uint64_t)> boundaryChanged;
    std::function<void(unsigned)> sliceSelected;
    std::function<bool(unsigned)> audition;
    unsigned selected{};
private:
    const sample::SamplePreview& sample;
    const plugin::EditorTelemetry& runtime;
    enum class Drag {None,Start,End,Boundary};Drag drag=Drag::None;
    sample::Generation dragGeneration;
    state::Region dragRegion;
    unsigned boundary{};
    std::uint64_t dragFrame{};
    std::uint64_t sourceFrame(float) const;
};
}
