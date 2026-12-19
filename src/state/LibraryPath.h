// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MediaPath.h"
#include "platform/MediaFiles.h"
#include <algorithm>
#include <string>

namespace marbls::state {
// Schema 1 keeps the absolute location for existing readers. For external
// recordings and portable files the optional root hint identifies its prefix.
inline std::string librarySuffix(std::string root,std::string path) {
    if(!savedAbsolutePath(root) || !savedAbsolutePath(path) || root.size()<2 ||
       root.find('\0')!=root.npos || path.find('\0')!=path.npos)return {};
    if(windowsPath(root)){
        std::replace(root.begin(),root.end(),'\\','/');
        std::replace(path.begin(),path.end(),'\\','/');
    }
    if(root.ends_with('/') || !path.starts_with(root+"/"))return {};
    auto suffix=path.substr(root.size()+1);
    if(suffix.empty() || suffix.ends_with('/') || suffix.find_first_of("\\:")!=suffix.npos)return {};
    std::string_view rest=suffix;
    while(!rest.empty()){
        const auto split=rest.find('/');
        auto part=rest.substr(0,split);
        if(part.empty() || part=="." || part=="..")return {};
        if(split==rest.npos)break;
        rest.remove_prefix(split+1);
    }
    return suffix;
}

// Worker only. Reject links and non-regular files anywhere below the chosen
// root. Never search other folders for a matching basename.
inline std::string libraryCandidate(const std::string& root,const std::string& suffix) {
    if(!localAbsolutePath(root) || suffix.empty())return {};
    auto path=root+"/"+suffix;
    if(path.size()>4096 || !localAbsolutePath(path) || librarySuffix(root,path)!=suffix)return {};
    files::Info info{};
    for(auto at=root.size();at!=path.npos;at=path.find('/',at+1)){
        if(files::lstat(path.substr(0,at).c_str(),&info)!=0 || !S_ISDIR(info.st_mode))return {};
    }
    if(files::lstat(path.c_str(),&info)!=0 || !S_ISREG(info.st_mode))return {};
    return path;
}
}
