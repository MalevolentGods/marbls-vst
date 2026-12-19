// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <string_view>

namespace marbls::state {
// A foreign absolute path is recovery metadata, never a local relative path.
inline bool windowsPath(std::string_view path) noexcept {
    if(path.size()<3 || path[1]!=':' || (path[2]!='/' && path[2]!='\\'))return false;
    if(!(('A'<=path[0] && path[0]<='Z') || ('a'<=path[0] && path[0]<='z')))return false;
    path.remove_prefix(3);
    while(!path.empty()){
        auto at=path.find_first_of("/\\");
        auto part=path.substr(0,at);
        if(part.empty() || part.back()=='.' || part.back()==' ' ||
           part.find_first_of(":*?\"<>|")!=part.npos)return false;
        if(at==path.npos)break;
        path.remove_prefix(at+1);
    }
    return true;
}
inline bool unixPath(std::string_view path) noexcept {
    return path.starts_with("/") && !path.starts_with("//");
}
inline bool savedAbsolutePath(std::string_view path) noexcept {
    return unixPath(path) || windowsPath(path);
}
inline bool localAbsolutePath(std::string_view path) noexcept {
#ifdef _WIN32
    return windowsPath(path);
#else
    return unixPath(path);
#endif
}
}
