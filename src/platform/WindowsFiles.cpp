// SPDX-License-Identifier: AGPL-3.0-only
#include "MediaFiles.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstring>

namespace marbls::files {
namespace {
// Worker-only. Keep paths bounded even when the process has long paths disabled.
using Path=std::array<wchar_t, 4608>;
constexpr DWORD sharing=FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE;
HANDLE handle(int fd) noexcept { return reinterpret_cast<HANDLE>(_get_osfhandle(fd)); }
int failure(DWORD code=GetLastError()) noexcept {
    switch(code) {
        case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: case ERROR_INVALID_DRIVE: errno=ENOENT; break;
        case ERROR_DIRECTORY: errno=ENOTDIR; break;
        case ERROR_FILE_EXISTS: case ERROR_ALREADY_EXISTS: errno=EEXIST; break;
        case ERROR_DISK_FULL: errno=ENOSPC; break;
        case ERROR_ACCESS_DENIED: case ERROR_SHARING_VIOLATION: errno=EACCES; break;
        case ERROR_FILENAME_EXCED_RANGE: errno=ENAMETOOLONG; break;
        default: errno=EIO;
    }
    return -1;
}
bool absolute(const char* path,Path& output) noexcept {
    if (!state::windowsPath(path)) { errno=EINVAL; return false; }
    std::copy_n(L"\\\\?\\",4,output.begin());
    auto count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,output.data()+4,output.size()-4);
    if (!count) { errno=EINVAL; return false; }
    std::replace(output.begin()+4,output.begin()+4+count,L'/',L'\\');
    return true;
}
bool child(int parent,const char* name,Path& output) noexcept {
    std::string_view leaf(name);
    if (leaf.empty() || leaf.size()>255 || leaf.back()=='.' || leaf.back()==' ' ||
        leaf.find_first_of("/\\:*?\"<>|")!=leaf.npos) { errno=EINVAL; return false; }
    auto n=GetFinalPathNameByHandleW(handle(parent),output.data(),output.size(),FILE_NAME_NORMALIZED);
    if (!n || n>=output.size()-1) { errno=ENAMETOOLONG; return false; }
    if (output[n-1]!=L'\\') output[n++]=L'\\';
    if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,output.data()+n,static_cast<int>(output.size()-n))) {
        errno=EINVAL; return false;
    }
    return true;
}
Timestamp stamp(LARGE_INTEGER raw) noexcept {
    return {raw.QuadPart/10000000-11644473600LL,raw.QuadPart%10000000*100};
}
int describe(HANDLE h,Info* info) noexcept {
    BY_HANDLE_FILE_INFORMATION id{};
    FILE_BASIC_INFO basic{};
    if (!GetFileInformationByHandle(h,&id) ||
        !GetFileInformationByHandleEx(h,FileBasicInfo,&basic,sizeof basic)) return failure();
    if (id.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) { errno=ELOOP; return -1; }
    *info={id.dwVolumeSerialNumber,(std::uint64_t(id.nFileIndexHigh)<<32)|id.nFileIndexLow,
           (id.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)?_S_IFDIR:_S_IFREG,
           (std::int64_t(id.nFileSizeHigh)<<32)|id.nFileSizeLow,stamp(basic.LastWriteTime),stamp(basic.ChangeTime)};
    return 0;
}
constexpr DWORD attributes=FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT;
int inspect(const Path& path,Info* info) noexcept {
    HANDLE h=CreateFileW(path.data(),FILE_READ_ATTRIBUTES,sharing,nullptr,OPEN_EXISTING,attributes,nullptr);
    if (h==INVALID_HANDLE_VALUE) return failure();
    int result=describe(h,info);
    CloseHandle(h);
    return result;
}
int acquire(const Path& path,int flags) noexcept {
    const bool directory=flags&O_DIRECTORY;
    const bool writing=flags&O_RDWR;
    // Deny directory rename/deletion for the lifetime of each selected component.
    HANDLE h=CreateFileW(path.data(),GENERIC_READ|(writing?GENERIC_WRITE:0),
                         directory?(FILE_SHARE_READ|FILE_SHARE_WRITE):sharing,nullptr,
                         (flags&O_CREAT)?CREATE_NEW:OPEN_EXISTING,attributes,nullptr);
    if (h==INVALID_HANDLE_VALUE) return failure();
    Info info{};
    if (describe(h,&info)<0) { CloseHandle(h); return -1; }
    if (directory!=bool(S_ISDIR(info.st_mode))) { CloseHandle(h); errno=ENOTDIR; return -1; }
    int fd=_open_osfhandle(reinterpret_cast<intptr_t>(h),_O_BINARY|_O_NOINHERIT|(writing?_O_RDWR:_O_RDONLY));
    if (fd<0) CloseHandle(h);
    return fd;
}
}
int open(const char* path,int flags) noexcept {
    Path value;
    return absolute(path,value)?acquire(value,flags):-1;
}
int openat(int dir,const char* name,int flags,int) noexcept {
    Path value;
    return child(dir,name,value)?acquire(value,flags):-1;
}
int fstat(int fd,Info* info) noexcept { return describe(handle(fd),info); }
int status(const char* path,Info* info) noexcept {
    Path value;
    return absolute(path,value)?inspect(value,info):-1;
}
int fstatat(int parent,const char* name,Info* info,int) noexcept {
    Path value;
    return child(parent,name,value)?inspect(value,info):-1;
}
int mkdirat(int parent,const char* name,int) noexcept {
    Path value;
    if (!child(parent,name,value)) return -1;
    return CreateDirectoryW(value.data(),nullptr)?0:failure();
}
int unlinkat(int parent,const char* name,int) noexcept {
    Path value;
    if (!child(parent,name,value)) return -1;
    return DeleteFileW(value.data())?0:failure();
}
char* realpath(const char* path,std::nullptr_t) noexcept {
    int fd=open(path,O_DIRECTORY|O_RDONLY);
    if (fd<0) return nullptr;
    Path name;
    auto count=GetFinalPathNameByHandleW(handle(fd),name.data(),name.size(),FILE_NAME_NORMALIZED);
    close(fd);
    if (count<7 || count>=name.size() || name[5]!=L':') { errno=EINVAL; return nullptr; }
    char buffer[4097];
    if (!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,name.data()+4,-1,buffer,sizeof buffer,nullptr,nullptr)) {
        errno=ENAMETOOLONG; return nullptr;
    }
    std::replace(buffer,buffer+std::strlen(buffer),'\\','/');
    return _strdup(buffer);
}
int pread(int fd,void* data,std::size_t size,std::int64_t offset) noexcept {
    OVERLAPPED at{};
    at.Offset=static_cast<DWORD>(offset);
    at.OffsetHigh=static_cast<DWORD>(offset>>32);
    DWORD n{};
    if (!ReadFile(handle(fd),data,static_cast<DWORD>(std::min<std::size_t>(size,INT_MAX)),&n,&at))
        return GetLastError()==ERROR_HANDLE_EOF?0:failure();
    return static_cast<int>(n);
}
bool flush(int fd) noexcept {
    if (FlushFileBuffers(handle(fd))) return true;
    HANDLE writer=ReOpenFile(handle(fd),GENERIC_WRITE,sharing,0);
    if (writer==INVALID_HANDLE_VALUE) { failure(); return false; }
    bool result=FlushFileBuffers(writer)!=FALSE;
    if (!result) failure();
    CloseHandle(writer);
    return result;
}
bool retainIdentityOnly(int& fd) noexcept {
    // ReplaceFileW needs exclusive data access to the replacement. Keep the
    // file ID pinned without holding read/write access or reopening by name.
    HANDLE h=ReOpenFile(handle(fd),FILE_READ_ATTRIBUTES,sharing,0);
    if (h==INVALID_HANDLE_VALUE) { failure(); return false; }
    int next=_open_osfhandle(reinterpret_cast<intptr_t>(h),_O_BINARY|_O_NOINHERIT|_O_RDONLY);
    if (next<0) { CloseHandle(h); return false; }
    int previous=fd;
    fd=next;
    return close(previous)==0;
}
int fsync(int directory) noexcept {
    Info info{};
    return fstat(directory,&info)==0 && S_ISDIR(info.st_mode)?0:-1;
}
int publish(int dir,std::string& temporary,const std::string& target,bool swap) noexcept {
    Path source,dest;
    if (!child(dir,temporary.c_str(),source) || !child(dir,target.c_str(),dest)) return -1;
    if (!swap) return MoveFileExW(source.data(),dest.data(),MOVEFILE_WRITE_THROUGH)?0:failure();
    // ReplaceFile preserves the displaced file under a separate name. Transfer
    // that name to the caller for its identity check and possible rollback.
    try {
        std::string backup=temporary+".bak";
        Path saved;
        if (!child(dir,backup.c_str(),saved)) return -1;
        if (GetFileAttributesW(saved.data())!=INVALID_FILE_ATTRIBUTES) { errno=EEXIST; return -1; }
        if (GetLastError()!=ERROR_FILE_NOT_FOUND) return failure();
        if (!ReplaceFileW(dest.data(),source.data(),saved.data(),0,nullptr,nullptr)) return failure();
        temporary.swap(backup);
        return 0;
    } catch (...) { errno=ENOMEM; return -1; }
}
}
