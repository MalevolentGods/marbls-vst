// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <string>
#include <string_view>
#include <sys/stat.h>
namespace marbls::state {
bool sameFileIdentity(const struct stat&,const struct stat&) noexcept;
bool sameFileVersion(const struct stat&,const struct stat&) noexcept;
class ProjectDirectory {
    const char* mediaFolder = "MARBLS";
    int rootFd=-1,samplesFd=-1,mediaFd=-1;
    struct stat rootIdentity{},samplesIdentity{},mediaIdentity{};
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
