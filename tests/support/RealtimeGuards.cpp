// SPDX-License-Identifier: AGPL-3.0-only
#include "RealtimeGuards.h"
#include <atomic>
#include <cstdlib>
#include <cstdio>
#include <cstdarg>
#include <fcntl.h>
#include <malloc/malloc.h>
#include <os/lock.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace marbls::test {
namespace {
struct Owner { std::atomic<std::uintptr_t> thread{}; std::atomic<unsigned> depth{}; };
// No thread_local: the first Darwin TLV access can itself allocate.
std::array<Owner,16> owners{};
std::array<std::atomic<std::uint64_t>,static_cast<unsigned>(Forbidden::Count)> violations{};
std::atomic<std::uint64_t> entries{}, exits{}, unavailable{};
std::uintptr_t currentThread() noexcept { return reinterpret_cast<std::uintptr_t>(pthread_self()); }
static_assert(std::atomic<std::uintptr_t>::is_always_lock_free);
static_assert(std::atomic<unsigned>::is_always_lock_free);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
}
bool GuardCounts::clean() const noexcept {
    if(unavailable || entries!=exits) return false;
    for(auto n:violations) if(n) return false;
    return true;
}
void resetGuards() noexcept {
    for(auto& n:violations) n.store(0,std::memory_order_relaxed);
    entries.store(0,std::memory_order_relaxed); exits.store(0,std::memory_order_relaxed);
    unavailable.store(0,std::memory_order_relaxed);
}
GuardCounts guardCounts() noexcept {
    GuardCounts out;
    for(std::size_t i=0;i<violations.size();++i) out.violations[i]=violations[i].load(std::memory_order_relaxed);
    out.entries=entries.load(std::memory_order_relaxed); out.exits=exits.load(std::memory_order_relaxed);
    out.unavailable=unavailable.load(std::memory_order_relaxed); return out;
}
void forbidden(Forbidden kind) noexcept {
    auto index=static_cast<unsigned>(kind);
    if(index>=violations.size()) return;
    auto thread=currentThread();
    for(auto& owner:owners) {
        if(owner.thread.load(std::memory_order_acquire)==thread && owner.depth.load(std::memory_order_relaxed)) {
            violations[index].fetch_add(1,std::memory_order_relaxed); return;
        }
    }
}
RealtimeScope::RealtimeScope(bool enabled) noexcept {
    if(!enabled) return;
    entries.fetch_add(1,std::memory_order_relaxed);
    auto thread=currentThread();
    for(std::size_t i=0;i<owners.size();++i) {
        if(owners[i].thread.load(std::memory_order_acquire)==thread) {
            slot_=static_cast<int>(i); owners[i].depth.fetch_add(1,std::memory_order_relaxed); return;
        }
    }
    for(std::size_t i=0;i<owners.size();++i) {
        std::uintptr_t empty=0;
        if(owners[i].thread.compare_exchange_strong(empty,thread,std::memory_order_acq_rel)) {
            slot_=static_cast<int>(i); owners[i].depth.store(1,std::memory_order_relaxed); return;
        }
    }
    slot_=-2; unavailable.fetch_add(1,std::memory_order_relaxed);
}
RealtimeScope::~RealtimeScope() {
    if(slot_==-1) return;
    if(slot_>=0) {
        auto& owner=owners[slot_];
        if(owner.depth.fetch_sub(1,std::memory_order_relaxed)==1) owner.thread.store(0,std::memory_order_release);
    }
    exits.fetch_add(1,std::memory_order_relaxed);
}
SdkEntryScope::SdkEntryScope(BoundaryProbe* p, plugin::EntryKind kind,
                           std::uint32_t frames, std::uint32_t rate) noexcept
    : probe_(p), guard_(p && p->guards) {
    if(probe_ && probe_->timing) token_=probe_->timing->begin(probe_->clock(),frames,rate,kind);
}
SdkEntryScope::~SdkEntryScope() {
    if(probe_ && probe_->timing) probe_->timing->end(token_,probe_->clock());
}
} // namespace marbls::test

// Development dylib only. dyld excludes the interposer image from its own
// replacement bindings, so each wrapper calls the original symbol directly.
// Keep actual entry-call negative controls: sanitizer interposers can change this.
#if MARBLS_SYSTEM_INTERPOSITION
namespace {
using marbls::test::forbidden;
using marbls::test::Forbidden;
#define MARBLS_INTERPOSE(name) \
    __attribute__((used,section("__DATA,__interpose"))) \
    static const struct { const void* replacement; const void* original; } pair_##name = \
        {reinterpret_cast<const void*>(&hook_##name),reinterpret_cast<const void*>(&::name)};
#define MARBLS_HOOK(result,name,kind,params,args) \
    result hook_##name params { forbidden(Forbidden::kind); return ::name args; } \
    MARBLS_INTERPOSE(name)
MARBLS_HOOK(void*,malloc,Allocate,(size_t n),(n))
MARBLS_HOOK(void*,calloc,Allocate,(size_t n,size_t s),(n,s))
MARBLS_HOOK(void*,valloc,Allocate,(size_t n),(n))
MARBLS_HOOK(void*,aligned_alloc,Allocate,(size_t a,size_t n),(a,n))
MARBLS_HOOK(int,posix_memalign,Allocate,(void** p,size_t a,size_t n),(p,a,n))
MARBLS_HOOK(void,free,Free,(void* p),(p))
void* hook_realloc(void* p,size_t n) { forbidden(Forbidden::Allocate); if(p) forbidden(Forbidden::Free); return ::realloc(p,n); }
MARBLS_INTERPOSE(realloc)
void* hook_reallocf(void* p,size_t n) { forbidden(Forbidden::Allocate); if(p) forbidden(Forbidden::Free); return ::reallocf(p,n); }
MARBLS_INTERPOSE(reallocf)
MARBLS_HOOK(void*,malloc_zone_malloc,Allocate,(malloc_zone_t* z,size_t n),(z,n))
MARBLS_HOOK(void*,malloc_zone_calloc,Allocate,(malloc_zone_t* z,size_t n,size_t s),(z,n,s))
MARBLS_HOOK(void,malloc_zone_free,Free,(malloc_zone_t* z,void* p),(z,p))
MARBLS_HOOK(int,pthread_mutex_lock,Lock,(pthread_mutex_t* p),(p))
MARBLS_HOOK(int,pthread_mutex_trylock,Lock,(pthread_mutex_t* p),(p))
MARBLS_HOOK(int,pthread_mutex_unlock,Lock,(pthread_mutex_t* p),(p))
MARBLS_HOOK(int,pthread_rwlock_rdlock,Lock,(pthread_rwlock_t* p),(p))
MARBLS_HOOK(int,pthread_rwlock_wrlock,Lock,(pthread_rwlock_t* p),(p))
MARBLS_HOOK(int,pthread_rwlock_unlock,Lock,(pthread_rwlock_t* p),(p))
MARBLS_HOOK(void,os_unfair_lock_lock,Lock,(os_unfair_lock_t p),(p))
MARBLS_HOOK(bool,os_unfair_lock_trylock,Lock,(os_unfair_lock_t p),(p))
MARBLS_HOOK(void,os_unfair_lock_unlock,Lock,(os_unfair_lock_t p),(p))
MARBLS_HOOK(int,pthread_cond_wait,Wait,(pthread_cond_t* c,pthread_mutex_t* p),(c,p))
MARBLS_HOOK(int,pthread_cond_timedwait,Wait,(pthread_cond_t* c,pthread_mutex_t* p,const timespec* t),(c,p,t))
MARBLS_HOOK(int,pthread_join,Wait,(pthread_t p,void** out),(p,out))
MARBLS_HOOK(int,nanosleep,Wait,(const timespec* t,timespec* rem),(t,rem))
int hook_open(const char* path,int flags,...) {
    forbidden(Forbidden::File);
    if(flags & O_CREAT) { va_list args; va_start(args,flags); int mode=va_arg(args,int); va_end(args); return ::open(path,flags,mode); }
    return ::open(path,flags);
}
MARBLS_INTERPOSE(open)
MARBLS_HOOK(ssize_t,read,File,(int fd,void* p,size_t n),(fd,p,n))
MARBLS_HOOK(ssize_t,write,File,(int fd,const void* p,size_t n),(fd,p,n))
MARBLS_HOOK(ssize_t,pread,File,(int fd,void* p,size_t n,off_t o),(fd,p,n,o))
MARBLS_HOOK(ssize_t,pwrite,File,(int fd,const void* p,size_t n,off_t o),(fd,p,n,o))
MARBLS_HOOK(off_t,lseek,File,(int fd,off_t o,int whence),(fd,o,whence))
MARBLS_HOOK(int,close,File,(int fd),(fd))
MARBLS_HOOK(int,fstat,File,(int fd,struct stat* s),(fd,s))
MARBLS_HOOK(int,fsync,File,(int fd),(fd))
MARBLS_HOOK(FILE*,fopen,File,(const char* p,const char* m),(p,m))
MARBLS_HOOK(size_t,fread,File,(void* p,size_t s,size_t n,FILE* f),(p,s,n,f))
MARBLS_HOOK(size_t,fwrite,File,(const void* p,size_t s,size_t n,FILE* f),(p,s,n,f))
MARBLS_HOOK(int,fclose,File,(FILE* f),(f))
MARBLS_HOOK(int,socket,Network,(int domain,int type,int protocol),(domain,type,protocol))
MARBLS_HOOK(int,connect,Network,(int fd,const sockaddr* a,socklen_t n),(fd,a,n))
MARBLS_HOOK(ssize_t,send,Network,(int fd,const void* p,size_t n,int flags),(fd,p,n,flags))
MARBLS_HOOK(ssize_t,recv,Network,(int fd,void* p,size_t n,int flags),(fd,p,n,flags))
MARBLS_HOOK(ssize_t,sendto,Network,(int fd,const void* p,size_t n,int flags,const sockaddr* a,socklen_t s),(fd,p,n,flags,a,s))
MARBLS_HOOK(ssize_t,recvfrom,Network,(int fd,void* p,size_t n,int flags,sockaddr* a,socklen_t* s),(fd,p,n,flags,a,s))
#undef MARBLS_HOOK
#undef MARBLS_INTERPOSE
}
#endif
