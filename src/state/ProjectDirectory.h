// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "platform/MediaFiles.h"
#include <string>
#include <string_view>
namespace marbls::state {
bool sameFileIdentity(const files::Info&,const files::Info&) noexcept;
bool sameFileVersion(const files::Info&,const files::Info&) noexcept;
class ProjectDirectory {
    const char* mediaFolder = "MARBLS";
    int rootFd=-1,samplesFd=-1,mediaFd=-1;
    files::Info rootIdentity{},samplesIdentity{},mediaIdentity{};
public:
    std::string root;
    ~ProjectDirectory();
    ProjectDirectory()=default;
    ProjectDirectory(const ProjectDirectory&)=delete;
    ProjectDirectory& operator=(const ProjectDirectory&)=delete;
    bool open(std::string_view explicitRoot,bool create,std::string_view reference = {});
    bool stable() const noexcept;
    bool sync() const noexcept;
    int descriptor() const noexcept {return mediaFd;}
    int openFile(std::string_view relative) const;
    static bool validRelative(std::string_view) noexcept;
};
}
