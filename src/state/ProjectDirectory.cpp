// SPDX-License-Identifier: AGPL-3.0-only
#include "ProjectDirectory.h"
#include <cerrno>
#include <cstdlib>
namespace marbls::state {
namespace {
constexpr std::string_view currentPrefix = "Samples/MARBLS/";
constexpr std::string_view legacyPrefix = "Samples/MalevolentMucs/";
}
bool sameFileIdentity(const files::Info& a,const files::Info& b) noexcept {return a.st_dev==b.st_dev && a.st_ino==b.st_ino && (a.st_mode&S_IFMT)==(b.st_mode&S_IFMT);}
bool sameFileVersion(const files::Info& a,const files::Info& b) noexcept {return sameFileIdentity(a,b) && a.st_size==b.st_size && a.st_mtimespec.tv_sec==b.st_mtimespec.tv_sec && a.st_mtimespec.tv_nsec==b.st_mtimespec.tv_nsec && a.st_ctimespec.tv_sec==b.st_ctimespec.tv_sec && a.st_ctimespec.tv_nsec==b.st_ctimespec.tv_nsec;}
ProjectDirectory::~ProjectDirectory(){if(mediaFd>=0)files::close(mediaFd);if(samplesFd>=0)files::close(samplesFd);if(rootFd>=0)files::close(rootFd);}
bool ProjectDirectory::open(std::string_view selected,bool create,std::string_view reference){
    // Resolve only the folder named in saved state. Never fall back to a
    // same-named file in another folder or create a legacy collection.
    if (rootFd >= 0 || (create ? !reference.empty() : !validRelative(reference))) {
        errno = EINVAL;
        return false;
    }
    mediaFolder = reference.starts_with(legacyPrefix) ? "MalevolentMucs" : "MARBLS";
    if(!state::localAbsolutePath(selected) || selected.size()>4096 || selected.find('\0')!=selected.npos){errno=EINVAL;return false;}
    std::string path(selected);char* resolved=files::realpath(path.c_str(),nullptr);if(!resolved)return false;
    try {root=resolved;}catch(...){::free(resolved);throw;}::free(resolved);
    if(root.size()>4096){errno=ENAMETOOLONG;return false;}
    rootFd=files::open(root.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(rootFd<0 || files::fstat(rootFd,&rootIdentity)!=0)return false;
    auto child=[&](int parent,const char* name,files::Info& identity){
        if(create && files::mkdirat(parent,name,0755)!=0 && errno!=EEXIST)return -1;
        int fd=files::openat(parent,name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return -1;
        if(files::fstat(fd,&identity)!=0){int e=errno;files::close(fd);errno=e;return -1;}return fd;
    };
    samplesFd=child(rootFd,"Samples",samplesIdentity);if(samplesFd<0)return false;
    mediaFd=child(samplesFd,mediaFolder,mediaIdentity);return mediaFd>=0 && stable();
}
bool ProjectDirectory::stable() const noexcept {
    files::Info r{},s{},m{};
    if(rootFd<0 || samplesFd<0 || mediaFd<0 || files::lstat(root.c_str(),&r)!=0 ||
       files::fstatat(rootFd,"Samples",&s,AT_SYMLINK_NOFOLLOW)!=0 || files::fstatat(samplesFd,mediaFolder,&m,AT_SYMLINK_NOFOLLOW)!=0 ||
       !sameFileIdentity(r,rootIdentity) || !sameFileIdentity(s,samplesIdentity) || !sameFileIdentity(m,mediaIdentity)){errno=ESTALE;return false;}return true;
}
bool ProjectDirectory::sync() const noexcept {
    // Persist each potentially newly-created directory entry, including Samples
    // in the selected root. An unsupported/error result is never called durable.
    return stable() && files::fsync(mediaFd)==0 && files::fsync(samplesFd)==0 && files::fsync(rootFd)==0 && stable();
}
bool ProjectDirectory::validRelative(std::string_view path) noexcept {
    const auto prefix = path.starts_with(legacyPrefix) ? legacyPrefix : currentPrefix;
    if(!path.starts_with(prefix))return false;auto name=path.substr(prefix.size());
    return !name.empty() && name.size()<=255 && name!="." && name!=".." && name.find_first_of("/:\\")==name.npos && name.find('\0')==name.npos;
}
int ProjectDirectory::openFile(std::string_view relative) const {
    if(!validRelative(relative) || !stable()){errno=EINVAL;return -1;}
    const auto prefix = std::string_view(mediaFolder) == "MARBLS" ? currentPrefix : legacyPrefix;
    if (!relative.starts_with(prefix)) { errno = EINVAL; return -1; }
    std::string name(relative.substr(prefix.size()));
    return files::openat(mediaFd,name.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
}
}
