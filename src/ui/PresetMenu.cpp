// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginEditor.h"
#include <algorithm>
#include <utility>

namespace marbls::ui {
namespace {
using Op=sample::MediaOperation;
constexpr int saveId=20, folderId=21, firstUser=100;
const juce::String settingsExtension=".marbls-settings";
juce::String str(std::string_view value){
    return juce::String::fromUTF8(value.data(),int(value.size()));
}
}

UserLibrary UserLibrary::scan(const juce::File& folder){
    UserLibrary result{folder};
    if(folder.isSymbolicLink() || !folder.createDirectory().wasOk() || !folder.isDirectory()){
        result.error="User folder unavailable";
        return result;
    }
    for(const auto& file:folder.findChildFiles(juce::File::findFiles|juce::File::ignoreHiddenFiles,false)){
        if(!file.isSymbolicLink() && file.hasFileExtension("marbls;mmucs;marbls-settings"))
            result.files.push_back(file);
    }
    std::sort(result.files.begin(),result.files.end(),[](const auto& a,const auto& b){
        return a.getFileName().compareNatural(b.getFileName())<0;
    });
    return result;
}

bool UserLibrary::validName(const juce::String& name){
    return name.isNotEmpty() && !name.startsWithChar('.') && name.getNumBytesAsUTF8()<=200 &&
        !name.containsAnyOf("/\\:\r\n\t") && name==juce::File::createLegalFileName(name);
}

void PresetButton::awaitMenu(){
    // Disabling the selector here can give focus back to a parameter slider.
    grabKeyboardFocus();
    pending=true;
}

bool PresetButton::takeMenuRequest(){
    return std::exchange(pending,false);
}

void PresetButton::focusLost(FocusChangeType cause){
    pending=false;
    juce::TextButton::focusLost(cause);
}

bool PresetButton::keyPressed(const juce::KeyPress& key){
    using Key=juce::KeyPress;
    if(pending && !key.getModifiers().isAnyModifierKeyDown()){
        if(key==Key::escapeKey){pending=false;return true;}
        if(key==Key::downKey || key==Key::upKey || key==Key::leftKey ||
           key==Key::rightKey || key==Key::returnKey)return true;
    }
    return juce::TextButton::keyPressed(key);
}

void PluginEditor::openPresetMenu(){
    if(!service || saveDialog)return;
    if(libraryScan.valid()){presetButton.awaitMenu();return;}
    try{
        libraryScan=std::async(std::launch::async,[]{
            const auto folder=juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                .getChildFile("Library/Audio/Presets/Malevolent Gods/MARBLS/User");
            return UserLibrary::scan(folder);
        });
    }catch(...){actionStatus="Cannot open User folder";return;}
    presetButton.awaitMenu();
}

juce::PopupMenu UserLibrary::menuFor(const juce::String& current) const{
    juce::PopupMenu menu,user;
    int id=1;
    for(auto& preset:state::factoryPresets()){
        auto label=juce::String(id).paddedLeft('0',2)+"   "+str(preset.name);
        menu.addItem(id++,label,true,current==str(preset.name));
    }
    id=firstUser;
    for(const auto& file:files){
        const auto label=file.getFileNameWithoutExtension();
        user.addItem(id++,label+str(file.hasFileExtension(settingsExtension)?"   ·   Settings":"   ·   With audio"));
    }
    if(files.empty())user.addItem(-1,error.isEmpty()?"No saved presets":error,false);
    user.addSeparator();
    user.addItem(folderId,str("Show User folder…"),error.isEmpty());
    menu.addSeparator();
    menu.addSubMenu("User",user);
    menu.addItem(saveId,str("Save preset…"),error.isEmpty());
    return menu;
}

void PluginEditor::showPresets(UserLibrary library){
    // JUCE needs a display to place the popup, even for an embedded editor.
    if(!juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()){
        actionStatus="Cannot open presets without a display.";
        return;
    }
    auto menu=library.menuFor(presetButton.getButtonText());
    menu.setLookAndFeel(&style);
    juce::Component::SafePointer<PluginEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetButton)
        .withMinimumWidth(presetButton.getWidth()).withDeletionCheck(*this),
        [safe,library=std::move(library)](int selected){
            if(!safe || !selected)return;
            if(selected==saveId){safe->saveUserPreset(library.folder);return;}
            if(selected==folderId){library.folder.startAsProcess();return;}
            if(selected>=firstUser && std::size_t(selected-firstUser)<library.files.size()){
                auto& file=library.files[selected-firstUser];
                safe->presetRequest(file.hasFileExtension(settingsExtension)?Op::LoadSettings:Op::LoadPortable,
                                    file.getFullPathName().toStdString());
            }else if(selected>0 && std::size_t(selected)<=state::factoryPresets().size()){
                safe->presetRequest(Op::Factory,state::factoryPresets()[selected-1].name);
            }
        });
}

void PluginEditor::presetRequest(Op op,std::string_view path){
    if(!service)return;
    for(auto& p:plugin::parameters())endGesture(p.id);
    actionStatus=service->requestMedia(op,path)?"":"Preset unavailable. Current sound retained.";
    poll();
}

void PluginEditor::saveUserPreset(const juce::File& folder){
    if(saveDialog)return;
    saveDialog=std::make_unique<juce::AlertWindow>("Save User preset",
        "Settings apply to your current recording. Including audio restores the entire sound.",
        juce::MessageBoxIconType::NoIcon,this);
    saveDialog->addTextEditor("name",{},"Preset name");
    includeAudio.setToggleState(false,juce::dontSendNotification);
    includeAudio.setEnabled(bool(sample.generation));
    includeAudio.setSize(290,28);
    saveDialog->addCustomComponent(&includeAudio);
    saveDialog->addButton("Save",1,juce::KeyPress(juce::KeyPress::returnKey));
    saveDialog->addButton("Cancel",0,juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<PluginEditor> safe(this);
    saveDialog->enterModalState(true,juce::ModalCallbackFunction::create([safe,folder](int result){
        if(!safe || !safe->saveDialog)return;
        auto name=safe->saveDialog->getTextEditorContents("name").trim();
        const bool audio=safe->includeAudio.getToggleState();
        safe->saveDialog.reset();
        if(!result)return;
        if(!UserLibrary::validName(name)){
            safe->actionStatus="Choose a short preset name without path characters.";
            return;
        }
        auto file=folder.getChildFile(name+(audio?".marbls":settingsExtension));
        safe->presetRequest(audio?Op::SavePortable:Op::SaveSettings,file.getFullPathName().toStdString());
    }),false);
}
}
