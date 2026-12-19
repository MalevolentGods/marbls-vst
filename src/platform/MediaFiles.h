// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "state/MediaPath.h"
#include <cerrno>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>

#ifndef _WIN32
#include <unistd.h>
namespace marbls::files {
using Info = struct stat;
using ::close, ::dup, ::fstat, ::fstatat, ::fsync, ::lstat, ::mkdirat, ::open, ::openat;
using ::pread, ::realpath, ::unlinkat, ::write;
inline int status(const char* path, Info* info) noexcept { return ::stat(path,info); }
inline bool flush(int fd) noexcept {
    if (::fcntl(fd,F_FULLFSYNC)==0) return true;
    return (errno==EINVAL || errno==ENOTSUP) && ::fsync(fd)==0;
}
inline int publish(int dir, std::string& temporary, const std::string& target, bool swap) noexcept {
    return ::renameatx_np(dir,temporary.c_str(),dir,target.c_str(),swap ? RENAME_SWAP : RENAME_EXCL);
}
inline constexpr bool directoryFlushSupported=true;
}
#else
#include <io.h>
#ifndef O_CLOEXEC
#define O_CLOEXEC _O_NOINHERIT
#endif
#ifndef O_DIRECTORY
#define O_DIRECTORY 0x100000
#endif
#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0x200000
#endif
#ifndef O_NONBLOCK
#define O_NONBLOCK 0
#endif
#ifndef AT_SYMLINK_NOFOLLOW
#define AT_SYMLINK_NOFOLLOW 0
#endif
#ifndef S_ISREG
#define S_ISREG(mode) (((mode) & _S_IFMT)==_S_IFREG)
#define S_ISDIR(mode) (((mode) & _S_IFMT)==_S_IFDIR)
#endif
#ifndef ESTALE
#define ESTALE EIO
#endif

namespace marbls::files {
struct Timestamp { std::int64_t tv_sec, tv_nsec; };
struct Info {
    std::uint64_t st_dev, st_ino;
    int st_mode;
    std::int64_t st_size;
    Timestamp st_mtimespec, st_ctimespec;
};
inline int close(int fd) noexcept { return _close(fd); }
inline int dup(int fd) noexcept { return _dup(fd); }
inline int write(int fd,const void* data,unsigned size) noexcept { return _write(fd,data,size); }
int pread(int,void*,std::size_t,std::int64_t) noexcept;
int open(const char*,int) noexcept;
int openat(int,const char*,int,int=0) noexcept;
int mkdirat(int,const char*,int) noexcept;
int unlinkat(int,const char*,int) noexcept;
int status(const char*,Info*) noexcept;
inline int lstat(const char* name,Info* out) noexcept { return status(name,out); }
int fstat(int,Info*) noexcept;
int fstatat(int,const char*,Info*,int) noexcept;
char* realpath(const char*,std::nullptr_t) noexcept;
bool flush(int) noexcept;
bool retainIdentityOnly(int& fd) noexcept;
int publish(int,std::string&,const std::string&,bool) noexcept;
// Windows has no equivalent to Darwin directory fsync for unprivileged callers.
inline constexpr bool directoryFlushSupported=false;
int fsync(int directory) noexcept;
}
#endif
