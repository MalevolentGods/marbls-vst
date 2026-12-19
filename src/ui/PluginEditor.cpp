// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginEditor.h"
#include "AbletonLibrary.h"
#include "state/MediaPath.h"
#include "WaveformView.h"
namespace marbls::ui {
namespace {
juce::String displayName(std::string_view path) {
    path.remove_prefix(path.find_last_of(state::windowsPath(path)?"/\\":"/")+1);
    return juce::String::fromUTF8(path.data(),int(path.size()));
}
bool busy(sample::ImportStage stage){return stage>=sample::ImportStage::Queued && stage<=sample::ImportStage::Publish;}
juce::String loading(sample::ImportStage stage){
    using S=sample::ImportStage;
    switch(stage){case S::Retirement:return "Loading: waiting for the previous sample to finish";
        case S::Hash:case S::Verify:return "Loading: verifying source";
        case S::Decode:return "Loading: decoding audio";
        case S::Waveform:return "Loading: preparing waveform";
        default:return "Loading recording...";}
}
}
PluginEditor::PluginEditor(std::shared_ptr<plugin::PluginSession> s,EditorGestures g):service(std::move(s)),gestures(std::move(g)),waveform(std::make_unique<WaveformView>(sample,runtime)){
    setLookAndFeel(&style);setOpaque(true);setName("MARBLS sample instrument");
    setFocusContainerType(juce::Component::FocusContainerType::keyboardFocusContainer);
    workspace.setComponentID("workspace");workspace.setViewedComponent(&content,false);
    workspace.setScrollBarsShown(true,false);workspace.setScrollBarThickness(10);addAndMakeVisible(workspace);
    for(auto& section:sections){section.setInterceptsMouseClicks(false,false);content.addAndMakeVisible(section);}
    lanePanel.setInterceptsMouseClicks(false,false);detailPanel.setInterceptsMouseClicks(false,false);
    content.addAndMakeVisible(lanePanel);content.addChildComponent(detailPanel);
    sections[0].title="RHYTHM";sections[0].accent=ink::mint;
    sections[1].title="VARIATION";sections[1].accent=ink::violet;
    sections[2].title="MEMORY";sections[2].accent=ink::gold;
    detailPanel.title="DEEPER SETTINGS";detailPanel.subtitle="Clock, variation and playback";
    addAndMakeVisible(emblem);content.addAndMakeVisible(memoryGeometry);
    memoryGeometry.setComponentID("memory-artwork");
    content.addAndMakeVisible(memoryHint);memoryHint.setFont(juce::Font(juce::FontOptions(11)));memoryHint.setColour(juce::Label::textColourId,ink::gold);
    for(auto* button:{&exploreButton,&detailsButton,&animationButton})addAndMakeVisible(button);
    exploreButton.setComponentID("explore-screen");detailsButton.setComponentID("details-screen");animationButton.setComponentID("animate-artwork");
    exploreButton.setToggleState(true,juce::dontSendNotification);animationButton.setToggleState(true,juce::dontSendNotification);
    exploreButton.onClick=[this]{navigate(false,selectedLane);};detailsButton.onClick=[this]{navigate(true,selectedLane);};
    animationButton.onClick=[this]{animationButton.setToggleState(!animationButton.getToggleState(),juce::dontSendNotification);poll();};
    animationButton.setTooltip("Let each lane move and illuminate its own pattern. Turn off for static artwork.");
    addAndMakeVisible(help);help.setColour(juce::Label::textColourId,ink::muted);help.setFont(juce::Font(juce::FontOptions(12)));help.setMinimumHorizontalScale(1);
    for(unsigned i=0;i<3;++i){
        auto& button=laneButtons[i];button.setComponentID("lane-select-"+juce::String(i+1));button.setButtonText("Lane "+juce::String(i+1)+" / X"+juce::String(i+1));
        button.setColour(juce::TextButton::buttonOnColourId,ink::lanes[i]);button.onClick=[this,i]{navigate(false,i);};content.addAndMakeVisible(button);
    }
    laneButtons[selectedLane].setToggleState(true,juce::dontSendNotification);
    presetButton.setComponentID("preset-selector");
    presetButton.setName("Presets");
    presetButton.setTooltip("Browse factory sounds, open User presets or save this sound.");
    presetButton.setColour(juce::TextButton::textColourOffId,ink::mint);
    presetButton.onClick=[this]{openPresetMenu();};
    addAndMakeVisible(presetButton);
    importButton.setComponentID("import");cancelButton.setComponentID("cancel");panicButton.setComponentID("panic");
    importButton.onClick=[this]{chooseFile();};cancelButton.onClick=[this]{cancelImport();};panicButton.onClick=[this]{panic();};
    mediaButton.setComponentID("media-actions");overwriteButton.setComponentID("confirm-overwrite");keepFileButton.setComponentID("decline-overwrite");
    addAndMakeVisible(mediaButton);addChildComponent(overwriteButton);addChildComponent(keepFileButton);
    mediaButton.onClick=[this]{
        if(!service)return;
        juce::PopupMenu menu;menu.addItem(1,"Replace recording...");menu.addItem(2,"Relink matching sample...");menu.addSeparator();
        menu.addItem(3,"Collect Sample Into Project...");menu.addItem(4,"Select Project Folder...");menu.addSeparator();
        menu.addItem(5,"Save portable preset...");menu.addItem(6,"Load portable preset...");
#ifdef _WIN32
        menu.addSeparator();
        const auto status=service->importStatus();
        menu.addItem(7,"Remember Selected Project Folder for Reopen",
                     status.operation==sample::MediaOperation::ProjectFolder &&
                     status.stage==sample::ImportStage::Ready && status.resultPath.size);
        menu.addItem(8,"Forget Remembered Project Folder",AbletonLibrary::projectPreference().existsAsFile());
#endif
        juce::Component::SafePointer<PluginEditor> safe(this);menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&mediaButton),[safe](int selected){
            if(safe && selected>=1 && selected<=6)safe->chooseMedia(static_cast<MediaAction>(selected-1));
#ifdef _WIN32
            if(safe && (selected==7 || selected==8)){
                juce::File root;
                if(selected==7){
                    const auto status=safe->service->importStatus();
                    if(status.operation!=sample::MediaOperation::ProjectFolder ||
                       status.stage!=sample::ImportStage::Ready || !status.resultPath.size)return;
                    root=juce::File(juce::String::fromUTF8(status.resultPath.view().data(),int(status.resultPath.size)));
                }
                safe->actionStatus=AbletonLibrary::rememberProject(root)?
                    (selected==7?"Reopen the Set to verify missing samples in the remembered folder.":"Project folder preference cleared."):
                    "Could not update the project folder preference.";
            }
#endif
        });
    };
    overwriteButton.onClick=[this]{confirmOverwrite(true);};keepFileButton.onClick=[this]{confirmOverwrite(false);};
    mediaButton.setTooltip("Recover, collect or save the sample for this instance.");
    captureButton.setComponentID("capture-pattern");resetButton.setComponentID("reset-capture");newPatternButton.setComponentID("new-pattern");patternStatus.setComponentID("pattern-status");
    captureButton.onClick=[this]{capturePattern();};resetButton.onClick=[this]{resetToCapture();};newPatternButton.onClick=[this]{newPattern();};
    captureButton.setTooltip("Retain the patch and full generator state at the next complete boundary, or immediately while stopped.");
    resetButton.setTooltip("Restore the captured controls and generator together. Clears pending playback and later exploration.");
    newPatternButton.setTooltip("Start a new working pattern while retaining the capture. Rhythm and X memory controls keep their current settings.");
    for(auto* c:std::array<juce::Component*,4>{&captureButton,&resetButton,&newPatternButton,&patternStatus})addAndMakeVisible(c);
    patternStatus.setColour(juce::Label::textColourId,juce::Colour(0xff83e5cf));patternStatus.setFont(juce::Font(juce::FontOptions(12)));
    importButton.setColour(juce::TextButton::buttonColourId,ink::mint);importButton.setColour(juce::TextButton::textColourOffId,juce::Colour(0xff111725));
    for(auto* button:{&cancelButton,&panicButton}){button->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff263246));button->setColour(juce::TextButton::textColourOffId,juce::Colour(0xffe8edf8));}
    cancelButton.setTooltip("Cancel preparation; keep the current recording.");panicButton.setTooltip("Release all voices. Playback resumes at the next transport start.");
    for(auto* component:std::array<juce::Component*,4>{&importButton,&cancelButton,&panicButton,&status})addAndMakeVisible(component);
    content.addAndMakeVisible(metadata);content.addAndMakeVisible(waveform.get());
    metadata.setColour(juce::Label::textColourId,juce::Colour(0xffe8edf8));status.setColour(juce::Label::textColourId,juce::Colour(0xffa5b4c8));
    sliceLabel.setText("Slices",juce::dontSendNotification);selectedLabel.setText("Slice",juce::dontSendNotification);
    sliceCount.setComponentID("slice-count");selectedSlice.setComponentID("slice-select");auditionButton.setComponentID("audition");overload.setComponentID("overload");
    for(unsigned i=1;i<=64;++i)sliceCount.addItem(juce::String(i),i);
    sliceCount.onChange=[this]{editSliceCount(sliceCount.getSelectedId());};
    selectedSlice.onChange=[this]{waveform->selected=unsigned(std::max(0,selectedSlice.getSelectedId()-1));waveform->repaint();};
    auditionButton.onClick=[this]{auditionSlice(unsigned(std::max(0,selectedSlice.getSelectedId()-1)));};
    auditionButton.setTooltip("Preview the selected slice forward while stopped, using lane 2's base controls.");
    for(auto* c:std::array<juce::Component*,6>{&sliceLabel,&sliceCount,&selectedLabel,&selectedSlice,&auditionButton,&regionLabel})content.addAndMakeVisible(c);
    addAndMakeVisible(overload);
    for(unsigned i=0;i<3;++i){laneFeedback[i].setComponentID("lane-feedback-"+juce::String(i+1));content.addAndMakeVisible(laneFeedback[i]);laneFeedback[i].setFont(juce::Font(juce::FontOptions(11)));laneFeedback[i].setColour(juce::Label::textColourId,ink::lanes[i]);laneFeedback[i].setInterceptsMouseClicks(false,false);}
    waveform->regionChanged=[this](state::Region r){return editRegion(r);};waveform->boundaryChanged=[this](unsigned i,std::uint64_t f){return editBoundary(i,f);};
    waveform->sliceSelected=[this](unsigned i){selectedSlice.setSelectedId(i+1,juce::dontSendNotification);};
    waveform->audition=[this](unsigned i){return auditionSlice(i);};
    for(std::size_t i=0;i<plugin::parameterCount;++i){const auto& p=plugin::parameters()[i];auto c=std::make_unique<ParameterControl>(p);
        c->choice.onChange=[this,i]{auto& control=*controls[i];auto selected=control.choice.getSelectedItemIndex();if(selected>=0)controlChanged(control.descriptor.id,control.descriptor.choiceValues[selected]);};
        c->slider.onDragStart=[this,id=p.id]{beginGesture(id);};c->slider.onDragEnd=[this,id=p.id]{endGesture(id);};
        c->slider.onValueChange=[this,i]{controlChanged(controls[i]->descriptor.id,controls[i]->slider.getValue());};
        if(p.id==0x202){addAndMakeVisible(c.get());c->setCompact(true);}
        else content.addAndMakeVisible(c.get());
        if(p.id==0x102)c->setCompact(true);
        if(p.id>=0x300 && ((p.id-0x300)%0x20==1 || (p.id-0x300)%0x20==2))c->setCompact(true);
        controls[i]=std::move(c);
    }
    sendLookAndFeelChange();setSize(1000,760);poll();startTimerHz(30);
}
PluginEditor::~PluginEditor(){stopTimer();saveDialog.reset();chooser.reset();for(const auto& p:plugin::parameters())endGesture(p.id);workspace.setViewedComponent(nullptr,false);setLookAndFeel(nullptr);}
juce::Component* PluginEditor::controlComponent(plugin::ParamId id) const{auto index=plugin::parameterIndex(id);return index && controls[*index]?controls[*index]->widget():nullptr;}
bool PluginEditor::beginGesture(plugin::ParamId id){auto index=plugin::parameterIndex(id);if(!index || activeGestures[*index] || !gestures.begin || !gestures.begin(id))return false;activeGestures[*index]=true;return true;}
bool PluginEditor::performGesture(plugin::ParamId id,double value){auto index=plugin::parameterIndex(id);if(!index || !activeGestures[*index] || !plugin::toNormalized(id,value) || !gestures.perform)return false;
    if(!gestures.perform(id,value)){actionStatus="Control busy; try again after playback processes the pending edits";return false;}actionStatus={};return true;}
bool PluginEditor::endGesture(plugin::ParamId id){auto index=plugin::parameterIndex(id);if(!index || !activeGestures[*index])return false;activeGestures[*index]=false;return gestures.end && gestures.end(id);}
void PluginEditor::controlChanged(plugin::ParamId id,double value){auto index=plugin::parameterIndex(id);if(!index)return;
    const bool oneShot=!activeGestures[*index];bool okay=!oneShot || beginGesture(id);if(okay)okay=performGesture(id,value);if(oneShot)endGesture(id);
    if(!okay){const auto values=gestures.read?gestures.read():runtime.controls;controls[*index]->setValue(values.values[*index]);}}
bool PluginEditor::actionResult(state::Accepted result){if(result.status==state::AcceptStatus::Accepted){actionStatus={};return true;}
    actionStatus=result.status==state::AcceptStatus::Busy?"Edit busy; let the pending change finish, then try again":"This edit is outside the recording or slice bounds";setStatus(actionStatus);return false;}
bool PluginEditor::editRegion(state::Region region){return service && actionResult(service->setRegion(region));}
bool PluginEditor::editSliceCount(unsigned count){return service && actionResult(service->setSliceCount(count));}
bool PluginEditor::editBoundary(unsigned index,std::uint64_t frame){return service && actionResult(service->moveBoundary(index,frame));}
bool PluginEditor::auditionSlice(unsigned slice){if(!service || !service->audition(slice))return false;actionStatus={};return true;}
bool PluginEditor::capturePattern(){return service && actionResult(service->capturePattern());}
bool PluginEditor::newPattern(){return service && actionResult(service->newPattern());}
bool PluginEditor::resetToCapture(){
    if(!service)return false;
    for(const auto& p:plugin::parameters())endGesture(p.id);
    if(!gestures.resetPattern)return actionResult(service->resetToCapture());
    if(gestures.resetPattern()){actionStatus={};return true;}
    actionStatus="Reset unavailable; capture a pattern first";setStatus(actionStatus);return false;
}
void PluginEditor::chooseFile(){
    chooseMedia(MediaAction::Replace);
}
void PluginEditor::chooseMedia(MediaAction action){
    if(chooser)return;
    const bool folder=action==MediaAction::Collect || action==MediaAction::ProjectFolder;
    const bool save=action==MediaAction::SavePortable,portable=save || action==MediaAction::LoadPortable;
    const char* title=action==MediaAction::Replace?"Import or replace one recording":action==MediaAction::Relink?"Relink the same sample":
        action==MediaAction::Collect?"Collect this sample into a project folder":action==MediaAction::ProjectFolder?"Select the moved project folder":save?"Save portable preset":"Load portable preset";
    chooser=std::make_unique<juce::FileChooser>(title,juce::File{},save?"*.marbls":portable?"*.marbls;*.mmucs":"*",true);
    juce::Component::SafePointer<PluginEditor> safe(this);
    const auto mode=save?juce::FileBrowserComponent::saveMode:juce::FileBrowserComponent::openMode;
    chooser->launchAsync(mode|(folder?juce::FileBrowserComponent::canSelectDirectories:juce::FileBrowserComponent::canSelectFiles),[safe,action](const juce::FileChooser& selected){
        if(!safe)return;auto file=selected.getResult();if(file!=juce::File{})safe->chosenMedia(action,file);
        // Defer dialog disposal until its callback has returned. SafePointer also
        // makes closing a view with an open native chooser harmless.
        juce::MessageManager::callAsync([safe]{if(safe)safe->chooser.reset();});
    });
}
bool PluginEditor::chosenFile(const juce::File& file){
    return chosenMedia(MediaAction::Replace,file);
}
bool PluginEditor::chosenMedia(MediaAction action,const juce::File& file){
    if(!service || file==juce::File{})return false;
    using Op=sample::MediaOperation;const auto operation=action==MediaAction::Replace?Op::Replace:action==MediaAction::Relink?Op::Relink:
        action==MediaAction::Collect?Op::Collect:action==MediaAction::ProjectFolder?Op::ProjectFolder:action==MediaAction::SavePortable?Op::SavePortable:Op::LoadPortable;
    auto path=file.getFullPathName().toStdString();auto id=service->requestMedia(operation,path);
    if(!id){actionStatus="Could not accept this media action for the current sample";setStatus(actionStatus);return false;}
    currentRequest=id;actionStatus={};poll();return true;
}
bool PluginEditor::confirmOverwrite(bool confirmed){if(!service || !service->confirmOverwrite(currentRequest,confirmed))return false;actionStatus={};poll();return true;}
bool PluginEditor::overwritePending() const{return awaitingOverwrite;}
void PluginEditor::cancelImport(){
    if(service && service->cancelImport(currentRequest)){actionStatus={};poll();setStatus("Operation cancelled; current recording retained");cancelButton.setEnabled(false);}
}
void PluginEditor::panic(){if(service)service->panic();setStatus("Panic: voices released; waiting for transport restart");}
bool PluginEditor::isInterestedInFileDrag(const juce::StringArray& files){return files.size()==1 && files[0].isNotEmpty();}
void PluginEditor::filesDropped(const juce::StringArray& files,int,int){
    if(!isInterestedInFileDrag(files)){setStatus("Drop one file at a time");return;}
    const juce::File file(files[0]);
    if(file.isDirectory())chosenMedia(MediaAction::ProjectFolder,file);
    else chosenFile(file);
}
void PluginEditor::poll(){
    ++polls;if(!service)return;
    const auto progress=service->importStatus();currentRequest=progress.request;
    sample=service->preview();runtime=service->editorTelemetry();const bool confirmation=progress.stage==sample::ImportStage::AwaitingOverwrite;
    const auto pattern=service->patternStatus();
    const auto name=pattern.presetName.view();
    presetButton.setButtonText(name.empty()?"Presets":juce::String::fromUTF8(name.data(),int(name.size())));
    if(libraryChange.valid() && libraryChange.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        bool ok=false;
        try{ok=libraryChange.get();}catch(...){}
        actionStatus=ok?"Library preference saved. Reopen Presets to browse.":"Cannot update library. Check the folder and write access.";
    }
    if(libraryScan.valid() && libraryScan.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        const bool requested=presetButton.takeMenuRequest();
        try{
            auto library=libraryScan.get();
            if(requested)showPresets(std::move(library));
        }catch(...){if(requested)actionStatus="User folder unavailable";}
    }
    const bool layoutChanged=awaitingOverwrite!=confirmation;awaitingOverwrite=confirmation;
    cancelButton.setEnabled(busy(progress.stage) || confirmation);overwriteButton.setVisible(confirmation);keepFileButton.setVisible(confirmation);patternStatus.setVisible(!confirmation);
    if(layoutChanged)resized();
    captureButton.setEnabled(bool(sample.generation) && !runtime.fault);
    resetButton.setEnabled(pattern.available && !runtime.fault);newPatternButton.setEnabled(!runtime.fault);
    patternStatus.setText(pattern.pending?(pattern.available?"Capture: Pending (previous available)":"Capture: Pending"):
        pattern.available?(pattern.workingChanged?"Capture: Available; working evolved":"Capture: Available"):"Capture: none",juce::dontSendNotification);
    if(sample.request && sample.identity.rate){auto filename=displayName(sample.path.view());
        auto text=filename+"  |  "+juce::String(double(sample.identity.frames)/sample.identity.rate,3)+" s  |  "+
            (sample.identity.layout==state::Layout::Mono?"mono":"stereo")+"  |  "+juce::String(sample.identity.rate)+" Hz  |  "+
            (sample.reference==state::ReferenceKind::FactoryDemo?"Factory demo":sample.reference==state::ReferenceKind::ProjectRelative?"Project-relative reference":sample.reference==state::ReferenceKind::PortablePayload?"Portable preset reference":"External reference");
        if(sample.libraryReference)text+="  |  Ableton User Library";
        if(sample.warnings&sample::frontPairWarning)text+="  |  Front pair selected";
        if(sample.warnings&sample::nonFiniteWarning)text+="  |  Non-finite samples replaced";
        metadata.setText(text,juce::dontSendNotification);metadata.setTooltip(text);
    }else metadata.setText("No recording loaded",juce::dontSendNotification);
    using S=sample::ImportStage;using Op=sample::MediaOperation;juce::String text;
    if(confirmation)text="Replace existing file \""+displayName(progress.resultPath.view())+"\"?";
    else if(busy(progress.stage))text=progress.operation==Op::Collect?"Collecting this instance's sample...":(progress.operation==Op::SavePortable || progress.operation==Op::SaveSettings)?"Preparing preset...":loading(progress.stage);
    else if(progress.stage==S::Ready){
        if(progress.operation==Op::Collect)text="Save the Live Set. Collected this instance's sample with a project-relative reference.";
        else if(progress.operation==Op::ProjectFolder)text="Save the Live Set. Project-relative sample recovered from the selected folder.";
        else if(progress.operation==Op::SavePortable || progress.operation==Op::SaveSettings){
            text=progress.operation==Op::SaveSettings?"Saved settings preset.":"Saved portable preset. Current sample reference retained.";
            if(progress.cleanupError){text+=" Cleanup incomplete.";if(!progress.retainedBackup.view().empty())text+=" Backup retained: "+juce::String(std::string(progress.retainedBackup.view()));}}
        else text=runtime.suspended?"Panic: waiting for transport restart":
            service->currentControls().values[*plugin::parameterIndex(0x200)]==1?"Ready: play MIDI notes 36, 38 or 42 to trigger the lanes":"Ready: start your host transport to play";
    }
    else if(progress.stage==S::Cancelled)text="Operation cancelled; current recording retained";
    else if(progress.stage==S::Failed || progress.stage==S::TimedOut)text=juce::String::fromUTF8(progress.status.message);
    if(!busy(progress.stage) && !confirmation && (sample.availability==sample::MediaAvailability::Missing || sample.availability==sample::MediaAvailability::Changed)){
        const auto recovery=sample.availability==sample::MediaAvailability::Missing?
            (sample.reference==state::ReferenceKind::ProjectRelative?"Missing Sample: silent. Drop the project folder here or use Media to select it.":"Missing Sample: silent. Relink matching audio or Replace."):
            "Changed Sample: silent. Relink matching audio or Replace.";
        text=(progress.stage==S::Failed || progress.stage==S::TimedOut)?juce::String(recovery)+" "+text:juce::String(recovery);
    }
    if(runtime.fault)text="Unsupported processing configuration; reinitialize the audio device";
    else {
        if(actionStatus.isNotEmpty() && !busy(progress.stage) && !confirmation){
            if(sample.availability==sample::MediaAvailability::Missing || sample.availability==sample::MediaAvailability::Changed)
                text+=" "+actionStatus;
            else text=actionStatus;
        }
        if(runtime.unsupportedContext && sample.generation)text+=" | Host tempo or position is unavailable; playback is paused";
    }
    setStatus(text);
    if(confirmation)status.setTooltip(text+"\n"+juce::String(std::string(progress.resultPath.view())));

    const auto values=gestures.read?gestures.read():service->currentControls();
    for(std::size_t i=0;i<controls.size();++i)if(controls[i] && !activeGestures[i])controls[i]->setValue(values.values[i]);
    for(unsigned lane=0;lane<3;++lane)controls[*plugin::parameterIndex(0x30d+lane*0x20)]->setEnabled(values.values[*plugin::parameterIndex(0x30c+lane*0x20)]==1);
    const bool current=sample.generation && sample.generation==runtime.generation;
    sliceCount.setEnabled(current);selectedSlice.setEnabled(current);sliceCount.setSelectedId(current?runtime.slices.requested:16,juce::dontSendNotification);
    const auto count=current?runtime.slices.count:0;
    if(selectedSlice.getNumItems()!=int(count)){auto chosen=std::clamp(selectedSlice.getSelectedId(),1,int(std::max(1u,count)));selectedSlice.clear(juce::dontSendNotification);
        for(unsigned i=1;i<=count;++i)selectedSlice.addItem(juce::String(i),i);if(count)selectedSlice.setSelectedId(chosen,juce::dontSendNotification);}
    waveform->selected=unsigned(std::max(0,selectedSlice.getSelectedId()-1));
    auditionButton.setEnabled(current && !runtime.playing && !runtime.midiVoices && !runtime.suspended && !runtime.fault);
    regionLabel.setText(current?"Region: "+juce::String(runtime.region.start)+" - "+juce::String(runtime.region.end)+" frames":"",juce::dontSendNotification);
    std::array<unsigned,3> voices{};for(unsigned i=0;i<std::min<unsigned>(runtime.playheadCount,runtime.playheads.size());++i)if(runtime.playheads[i].lane<3)++voices[runtime.playheads[i].lane];
    for(unsigned i=0;i<3;++i)laneFeedback[i].setText("Lane "+juce::String(i+1)+" / X"+juce::String(i+1)+"   "+juce::String(voices[i])+" / "+juce::String(int(service->currentControls().values[*plugin::parameterIndex(0x30b+i*0x20)]))+" voices",juce::dontSendNotification);
    overload.setText("Drops "+juce::String(runtime.overloads)+" / Clock "+juce::String(runtime.clockBacklog),juce::dontSendNotification);
    overload.setTooltip("Queued MIDI clocks: "+juce::String(runtime.clockBacklog)+". Maximum clock wait: "+
        juce::String(1000.*runtime.maximumClockLateness/std::max(1u,runtime.hostRate),3)+" ms, in addition to plugin latency.\nAudio deadline misses: "+juce::String(runtime.deadlineMisses)+
        ". Missing/invalid timing records: "+juce::String(runtime.timingLost+runtime.timingInvalid)+
        ". Output limiting observed: "+(runtime.outputLimited?"yes":"no")+". Non-finite output suppressed: "+(runtime.nonFiniteOutput?"yes":"no")+".");
    std::array<float,3> activity{};for(unsigned i=0;i<3;++i)activity[i]=voices[i]/8.f;
    emblem.setActivity(activity,animationButton.getToggleState());memoryGeometry.setActivity(activity,animationButton.getToggleState());
    const auto rhythm=values.values[*plugin::parameterIndex(0x107)],x=values.values[*plugin::parameterIndex(0x108)];
    memoryHint.setText(rhythm==0 && x==0?"Memory off\nEnable a group":rhythm!=1 && x!=1?"Memory locked\nCenter behavior":"Fresh / Repeat\n/ Shuffle",juce::dontSendNotification);
    waveform->repaint();
}
void PluginEditor::navigate(bool details,unsigned lane){
    if(lane>=3)return;
    for(auto& c:controls)if(c && !c->descriptor.choiceCount)c->slider.hideTextBox(false);
    for(const auto& p:plugin::parameters())endGesture(p.id);
    const bool screenChanged=showingDetails!=details;
    showingDetails=details;selectedLane=lane;
    exploreButton.setToggleState(!details,juce::dontSendNotification);detailsButton.setToggleState(details,juce::dontSendNotification);
    for(unsigned i=0;i<3;++i)laneButtons[i].setToggleState(i==lane,juce::dontSendNotification);
    if(screenChanged)workspace.setViewPosition(0,0);resized();updateHelp();
}
void PluginEditor::setStatus(const juce::String& text){
    status.setText(text,juce::dontSendNotification);
    status.setTooltip(text);
    updateHelp();
}
void PluginEditor::updateHelp(){
    juce::String description="Explore the dials. Capture a pattern you like, then try New Pattern. Shift-drag adjusts finely.";
    auto* hovered=juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
    auto* focused=juce::Component::getCurrentlyFocusedComponent();
    bool contextual=false;
    for(auto& c:controls)if(c && c->isVisible() && (c.get()==hovered || c->isParentOf(hovered) || c.get()==focused || c->isParentOf(focused))){description=c->help;contextual=true;break;}
    const auto message=status.getText();
    const bool showHelp=message.isEmpty() || (contextual && message.startsWith("Ready:") && !runtime.unsupportedContext);
    status.setVisible(!showHelp);
    help.setVisible(showHelp);
    help.setText(description,juce::dontSendNotification);help.setTooltip(description);
}
void PluginEditor::paint(juce::Graphics& g){
    g.fillAll(ink::background);
    g.setGradientFill(juce::ColourGradient(ink::panel.withAlpha(.8f),0,0,ink::background,float(getWidth()),100,false));g.fillRect(0,0,getWidth(),100);
    g.setColour(ink::text);g.setFont(juce::Font(juce::FontOptions(getWidth()<800?22.f:26.f,juce::Font::bold)));
    g.drawText("MARBLS",68,10,getWidth()-350,32,juce::Justification::left);
    g.setColour(ink::muted);g.setFont(juce::Font(juce::FontOptions(11)).withExtraKerningFactor(.12f));if(getWidth()>=800)g.drawText("GENERATIVE SAMPLE INSTRUMENT",70,40,getWidth()-350,18,juce::Justification::left);
    g.setColour(ink::line.withAlpha(.65f));g.drawHorizontalLine(help.getY()-5,18,float(getWidth()-18));
}
void PluginEditor::resized(){
    const int w=getWidth(),h=getHeight();const bool narrow=w<900;
    emblem.setBounds(12,8,52,52);
    const int start=w<800?182:316;
    const int space=w-270-start;
    const int width=std::min(space,260);
    presetButton.setBounds(start+(space-width)/2,17,width,34);
    if(auto index=plugin::parameterIndex(0x202);controls[*index])controls[*index]->setBounds(w-256,7,150,50);
    panicButton.setBounds(w-92,20,74,30);panicButton.setColour(juce::TextButton::textColourOffId,ink::coral);
    int x=18;auto button=[&](juce::TextButton& b,int width){b.setBounds(x,66,width,28);x+=width+6;};
    button(importButton,narrow?74:86);button(mediaButton,64);button(cancelButton,60);
    captureButton.setButtonText(narrow?"Capture":"Capture Pattern");resetButton.setButtonText(narrow?"Reset":"Reset to Capture");
    button(captureButton,narrow?82:118);button(resetButton,narrow?76:126);button(newPatternButton,104);
    exploreButton.setBounds(narrow?18:w-192,narrow?102:66,82,28);detailsButton.setBounds(narrow?106:w-104,narrow?102:66,86,28);
    const int top=narrow?140:104,footer=narrow?76:58;
    workspace.setBounds(18,top,w-36,std::max(80,h-top-footer));
    layoutWorkspace(workspace.getWidth());
    const int bottom=h-footer+2;
    const int rowY=h-32;
    help.setBounds(18,bottom,w-36,rowY-bottom);
    status.setBounds(18,bottom,w-36-(awaitingOverwrite?238:0),rowY-bottom);
    status.setFont(juce::Font(juce::FontOptions(12)));status.setMinimumHorizontalScale(1);
    patternStatus.setBounds(18,rowY,std::max(180,w-340),22);patternStatus.setFont(juce::Font(juce::FontOptions(11)));
    overload.setBounds(w-318,rowY,150,22);overload.setFont(juce::Font(juce::FontOptions(11)));overload.setColour(juce::Label::textColourId,runtime.overloads?ink::coral:ink::muted);
    animationButton.setBounds(w-166,rowY,148,22);
    overwriteButton.setBounds(w-250,bottom+(narrow?8:0),112,24);keepFileButton.setBounds(w-132,bottom+(narrow?8:0),114,24);
}
void PluginEditor::layoutWorkspace(int w){
    // Budget the complete canvas first. Only distribute surplus height to the
    // waveform and panels, otherwise resizing can never clear the scrollbar.
    const bool narrow=w<862;
    const int height=workspace.getHeight();
    const int sectionBase=narrow?162:148;
    const int groupBase=narrow?206:202;
    const int laneGap=narrow?12:6,summaryHeight=narrow?58:48;
    const int shapeBase=narrow?408:180;
    const int exploreMin=sectionBase+(narrow?2:1)*(groupBase+laneGap)+summaryHeight+shapeBase+(narrow?2:4);
    const int rows=narrow?4:3;
    const int detailMin=sectionBase+56+rows*128;
    const int minimum=showingDetails?detailMin:exploreMin;
    if(height<minimum)w-=workspace.getScrollBarThickness()+2;
    const int growth=narrow?0:std::max(0,height-minimum)/3;
    const int waveHeight=(narrow?96:88)+growth,sectionTop=sectionBase+growth;
    const int sliceY=waveHeight+(narrow?30:28);
    metadata.setBounds(0,0,w,20);metadata.setFont(juce::Font(juce::FontOptions(12)));
    waveform->setBounds(0,24,w,waveHeight);
    sliceLabel.setBounds(0,sliceY,42,26);sliceCount.setBounds(44,sliceY,58,26);
    selectedLabel.setBounds(118,sliceY,36,26);selectedSlice.setBounds(156,sliceY,58,26);auditionButton.setBounds(224,sliceY,80,26);
    regionLabel.setBounds(318,sliceY,w-318,26);regionLabel.setFont(juce::Font(juce::FontOptions(11)));regionLabel.setColour(juce::Label::textColourId,ink::muted);
    for(auto& c:controls)if(c && c->descriptor.id!=0x202)c->setVisible(false);
    auto place=[&](plugin::ParamId id,int x,int y,int width,int height){auto index=plugin::parameterIndex(id);if(!index || !controls[*index])return;auto& c=*controls[*index];c.setVisible(true);c.setBounds(x,y,width,height);};
    for(auto& s:sections)s.setVisible(!showingDetails);
    lanePanel.setVisible(!showingDetails);detailPanel.setVisible(showingDetails);memoryGeometry.setVisible(!showingDetails);memoryHint.setVisible(!showingDetails);
    for(unsigned i=0;i<3;++i){laneButtons[i].setVisible(!showingDetails);laneFeedback[i].setVisible(!showingDetails);}
    if(showingDetails){
        const int cols=narrow?3:4,cell=(w-28)/cols;
        const std::array<plugin::ParamId,11> ids{0x101,0x10a,0x10c,0x10d,0x10e,0x10f,0x200,0x201,0x203,0x204,0x205};
        const int rowHeight=128+std::max(0,height-detailMin-growth)/rows;
        detailPanel.setBounds(0,sectionTop,w,52+rows*rowHeight);
        for(unsigned i=0;i<ids.size();++i)place(ids[i],14+(i%cols)*cell,sectionTop+52+(i/cols)*rowHeight,cell-16,rowHeight-8);
        content.setSize(w,detailPanel.getBottom()+4);return;
    }
    const int rhythmWidth=narrow?(w-12)/2:int(w*.34),variationWidth=narrow?w-rhythmWidth-12:int(w*.25);
    const int memoryX=narrow?0:rhythmWidth+variationWidth+24,memoryY=narrow?sectionTop+groupBase+laneGap:sectionTop,memoryWidth=narrow?w:w-memoryX;
    sections[0].setBounds(0,sectionTop,rhythmWidth,groupBase+growth);sections[1].setBounds(rhythmWidth+12,sectionTop,variationWidth,groupBase+growth);
    sections[2].setBounds(memoryX,memoryY,memoryWidth,groupBase+growth);
    constexpr int dialTop=34;
    for(unsigned i=0;i<3;++i)place(std::array<plugin::ParamId,3>{0x100,0x103,0x104}[i],8+i*(rhythmWidth-16)/3,sectionTop+dialTop,(rhythmWidth-16)/3,groupBase-dialTop-30+growth);
    place(0x102,14,sections[0].getBottom()-30,rhythmWidth-28,28);
    for(unsigned i=0;i<2;++i)place(std::array<plugin::ParamId,2>{0x109,0x10b}[i],rhythmWidth+20+i*(variationWidth-16)/2,sectionTop+dialTop,(variationWidth-16)/2,196-dialTop+growth);
    const bool horizontalChoices=memoryWidth>=548;
    const int choiceWidth=std::clamp((memoryWidth-(horizontalChoices?250:0))/3,112,136);
    const int choiceArea=horizontalChoices?3*choiceWidth+20:choiceWidth;
    const int choicesX=memoryX+memoryWidth-14-choiceArea;
    const int dialWidth=choicesX-memoryX-22;
    const int dialHeight=sections[2].getHeight()-dialTop-2;
    place(0x105,memoryX+10,memoryY+dialTop-ParameterControl::dejaVuLabelLift,
          dialWidth,dialHeight+ParameterControl::dejaVuLabelLift);
    // Keep the rim clear of the dial label and percentage.
    memoryGeometry.setBounds(memoryX+10,memoryY+dialTop+12,dialWidth,dialHeight-24);
    const int choicesY=memoryY+(horizontalChoices?sections[2].getHeight()/2-8:42+growth/2);
    for(int i=0;i<3;++i)
        place(0x106+i,choicesX+(horizontalChoices?i*(choiceWidth+10):0),
              choicesY+(horizontalChoices?0:i*51),choiceWidth,50);
    memoryHint.setBounds(choicesX,choicesY-35,choiceArea,32);
    memoryHint.setJustificationType(juce::Justification::centred);
    memoryHint.setMinimumHorizontalScale(1);
    const int laneY=sections[2].getBottom()+laneGap,laneWidth=(w-24)/3;
    for(unsigned i=0;i<3;++i){const int x=i*(laneWidth+12);
        laneButtons[i].setBounds(x,laneY,laneWidth-76,28);place(0x300+i*0x20,x+laneWidth-70,laneY,70,28);
        laneFeedback[i].setBounds(x,laneY+28,laneWidth,20);
    }
    const int shapeY=laneY+summaryHeight;lanePanel.setBounds(0,shapeY,w,shapeBase+growth);
    lanePanel.title="SHAPE LANE "+juce::String(selectedLane+1);lanePanel.subtitle="";lanePanel.accent=ink::lanes[selectedLane];
    const plugin::ParamId base=0x300+selectedLane*0x20;
    const int triggerCell=(w-36)/3;
    for(unsigned i=0;i<3;++i){const auto id=base+std::array<unsigned,3>{12,13,11}[i];
        place(id,12+i*(triggerCell+6),shapeY+30,triggerCell,28);controls[*plugin::parameterIndex(id)]->setCompact(true);}

    const int soundWidth=narrow?w:w-170,columns=narrow?2:4,cell=(soundWidth-24)/columns;
    for(unsigned i=0;i<4;++i){const int x=12+(i%columns)*cell,y=shapeY+(narrow?38:32)+(i/columns)*130;
        // Base controls and their X amounts are separate targets, never overloaded rings.
        place(base+std::array<unsigned,4>{3,5,7,9}[i],x,y+34,cell/2+10,108+growth);
        place(base+std::array<unsigned,4>{4,6,8,10}[i],x+cell/2+12,y+46,cell/2-16,96+growth);
        auto& amount=*controls[*plugin::parameterIndex(base+std::array<unsigned,4>{4,6,8,10}[i])];amount.label.setText("X amount",juce::dontSendNotification);
    }
    const int mixerX=narrow?16:soundWidth+6,mixerY=narrow?shapeY+344:shapeY+66+growth/2;
    place(base+1,mixerX,mixerY,narrow?(w-48)/2:148,50);place(base+2,narrow?w/2:mixerX,narrow?mixerY:mixerY+54,narrow?(w-48)/2:148,50);
    content.setSize(w,lanePanel.getBottom()+(narrow?2:4));
}
}
