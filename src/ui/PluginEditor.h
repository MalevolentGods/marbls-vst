// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "plugin/PluginSession.h"
#include "EditorGestures.h"
#include "PresetMenu.h"
#include "InstrumentStyle.h"
#include "ParameterControl.h"
#include <juce_gui_basics/juce_gui_basics.h>
namespace marbls::ui {
class WaveformView;
enum class MediaAction {Replace,Relink,Collect,ProjectFolder,SavePortable,LoadPortable};
class PluginEditor final : public juce::Component,public juce::FileDragAndDropTarget,private juce::Timer {
public:
    explicit PluginEditor(std::shared_ptr<plugin::PluginSession>,EditorGestures={});
    ~PluginEditor() override;
    void chooseFile();
    bool chosenFile(const juce::File&);
    bool chosenMedia(MediaAction,const juce::File&);
    void chooseMedia(MediaAction);
    bool confirmOverwrite(bool);
    bool overwritePending() const;
    void cancelImport();
    void panic();
    juce::Component* controlComponent(plugin::ParamId) const;
    bool beginGesture(plugin::ParamId);
    bool performGesture(plugin::ParamId,double);
    bool endGesture(plugin::ParamId);
    bool editRegion(state::Region);
    bool editSliceCount(unsigned);
    bool editBoundary(unsigned,std::uint64_t);
    bool auditionSlice(unsigned);
    bool capturePattern();
    bool resetToCapture();
    bool newPattern();
    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&,int,int) override;
    void poll();
    int pollInterval() const{return getTimerInterval();}
    std::uint64_t pollCount() const{return polls;}
    std::uint64_t request() const{return currentRequest;}
    juce::String statusText() const{return status.getText();}
    juce::String metadataText() const{return metadata.getText();}
    const sample::SamplePreview& displayedPreview() const{return sample;}
    const plugin::EditorTelemetry& displayedRuntime() const{return runtime;}
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    void openPresetMenu();
    void showPresets(UserLibrary);
    void saveUserPreset(const juce::File&,bool ableton=false);
    void configureLibrary(juce::File);
    void browseLibrary(const juce::File&,bool selectRoot);
    void presetRequest(sample::MediaOperation,std::string_view);
    void timerCallback() override{poll();}
    bool actionResult(state::Accepted);
    void controlChanged(plugin::ParamId,double);
    void navigate(bool details,unsigned lane);
    void setStatus(const juce::String&);
    void updateHelp();
    void layoutWorkspace(int width);
    InstrumentStyle style;
    std::shared_ptr<plugin::PluginSession> service;
    EditorGestures gestures;
    std::array<bool,plugin::parameterCount> activeGestures{};
    std::unique_ptr<juce::FileChooser> chooser;
    PresetButton presetButton{"Presets"};
    juce::ToggleButton includeAudio{"Include sample"};
    std::unique_ptr<juce::AlertWindow> saveDialog;
    std::future<UserLibrary> libraryScan;
    std::future<bool> libraryChange;
    juce::TextButton importButton{"Import..."},cancelButton{"Cancel"},panicButton{"Panic"};
    juce::TextButton mediaButton{"Media..."},overwriteButton{"Replace file"},keepFileButton{"Keep existing"};
    juce::TextButton captureButton{"Capture Pattern"},resetButton{"Reset to Capture"},newPatternButton{"New Pattern"};
    juce::Label patternStatus;
    juce::Label status,metadata;
    sample::SamplePreview sample;
    plugin::EditorTelemetry runtime;
    std::unique_ptr<WaveformView> waveform;
    juce::ComboBox sliceCount,selectedSlice;
    juce::TextButton auditionButton{"Audition"};
    juce::Label sliceLabel,selectedLabel,regionLabel,overload;
    std::array<juce::Label,3> laneFeedback;
    juce::TextButton exploreButton{"Explore"},detailsButton{"Details"},animationButton{"Animate artwork"};
    std::array<juce::TextButton,3> laneButtons;
    juce::Viewport workspace;
    juce::Component content;
    std::array<InstrumentPanel,3> sections;
    InstrumentPanel lanePanel,detailPanel;
    GeometryView emblem,memoryGeometry{GeometryView::Design::memory};
    juce::Label help,memoryHint;
    std::array<std::unique_ptr<ParameterControl>,plugin::parameterCount> controls;
    unsigned selectedLane=1;
    bool showingDetails=false;
    juce::String actionStatus;
    juce::TooltipWindow tooltips{this,500};
    std::uint64_t currentRequest{},polls{};
    bool awaitingOverwrite=false;
};
}
