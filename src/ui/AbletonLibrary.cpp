// SPDX-License-Identifier: AGPL-3.0-only
#include "AbletonLibrary.h"
#include "state/MediaPath.h"
#include "platform/LibraryLocation.h"

namespace marbls::ui {
namespace {
bool directory(const juce::File& file) {
    return file.isDirectory() && !file.isSymbolicLink();
}
bool usable(const juce::File& root) {
    return root!=juce::File{} && root!=root.getParentDirectory() &&
           state::localAbsolutePath(root.getFullPathName().toStdString()) &&
           root.getFullPathName().getNumBytesAsUTF8()<=4096;
}
}

juce::File AbletonLibrary::preferenceFile() {
    auto base=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#ifndef _WIN32
    base=base.getChildFile("Application Support");
#endif
    return base.getChildFile("Malevolent Gods/MARBLS/ableton-library.txt");
}

juce::File AbletonLibrary::defaultRoot() {
#ifdef _WIN32
    auto base=juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
#else
    auto base=juce::File::getSpecialLocation(juce::File::userMusicDirectory);
#endif
    return base.getChildFile("Ableton/User Library");
}

juce::File AbletonLibrary::read() const {
    if(!preference.existsAsFile() || preference.isSymbolicLink() || preference.getSize()>4096)return {};
    auto text=preference.loadFileAsString();
    if(!state::localAbsolutePath(text.toStdString()))return {};
    juce::File root(text);
    return usable(root)?root:juce::File{};
}

bool AbletonLibrary::available(const juce::File& root) {
    if(!usable(root) || !directory(root))return false;
    for(auto name:{"Presets","Samples"}){
        auto parent=root.getChildFile(name);
        if(!directory(parent) || !directory(parent.getChildFile("MARBLS")))return false;
    }
    return true;
}

bool AbletonLibrary::choose(const juce::File& root) const {
    if(preference.isSymbolicLink())return false;
    if(root==juce::File{})return !preference.exists() || (preference.existsAsFile() && preference.deleteFile());
    if(!usable(root) || !directory(root))return false;
    for(auto name:{"Presets","Samples"}){
        auto parent=root.getChildFile(name);
        if(parent.isSymbolicLink() || parent.getChildFile("MARBLS").isSymbolicLink())return false;
        if(parent.getChildFile("MARBLS").createDirectory().failed())return false;
    }
    if(!available(root) || preference.getParentDirectory().createDirectory().failed())return false;
    auto text=root.getFullPathName();
    juce::TemporaryFile pending(preference,juce::TemporaryFile::useHiddenFile);
    return pending.getFile().appendData(text.toRawUTF8(),text.getNumBytesAsUTF8()) &&
           pending.overwriteTargetFileWithTemporary();
}
}

std::string marbls::platform::configuredLibraryRoot() {
    return ui::AbletonLibrary{ui::AbletonLibrary::preferenceFile()}.read().getFullPathName().toStdString();
}

#ifdef _WIN32
juce::File marbls::ui::AbletonLibrary::projectPreference() {
    return preferenceFile().getSiblingFile("project-folder.txt");
}
bool marbls::ui::AbletonLibrary::rememberProject(const juce::File& root) {
    const auto file=projectPreference();
    if(file.isSymbolicLink())return false;
    if(root==juce::File{})return !file.exists() || (file.existsAsFile() && file.deleteFile());
    if(!usable(root) || !directory(root) || file.getParentDirectory().createDirectory().failed())return false;
    juce::TemporaryFile pending(file,juce::TemporaryFile::useHiddenFile);
    const auto path=root.getFullPathName();
    return pending.getFile().appendData(path.toRawUTF8(),path.getNumBytesAsUTF8()) &&
           pending.overwriteTargetFileWithTemporary();
}
std::string marbls::platform::configuredProjectRoot() {
    const auto file=ui::AbletonLibrary::projectPreference();
    return ui::AbletonLibrary{file}.read().getFullPathName().toStdString();
}
#endif
