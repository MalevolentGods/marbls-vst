// SPDX-License-Identifier: AGPL-3.0-only
#include "CodecMemory.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
namespace marbls::sample {
struct CodecAllocation;
struct CodecMemoryLedger {
    CodecAllocation* head{};
    std::uint64_t limit{},failAt{},calls{},live{},peak{};bool failed=false;
};
struct alignas(std::max_align_t) CodecAllocation {
    CodecAllocation *previous{},*next{};CodecMemoryLedger* owner{};std::size_t bytes{};
};
static thread_local CodecMemoryLedger* current=nullptr; // Worker-only, never entered from audio.
static_assert(sizeof(CodecMemoryLedger)<=128);
[[noreturn]] void allocationFailure(){if(current)current->failed=true;throw std::bad_alloc();}
void* allocate(std::size_t bytes){
    if(bytes>std::numeric_limits<std::size_t>::max()-sizeof(CodecAllocation))allocationFailure();
    auto total=bytes+sizeof(CodecAllocation);
    if(current){++current->calls;
        if(current->failed || (current->failAt && current->calls==current->failAt) ||
           current->live>current->limit || total>current->limit-current->live)allocationFailure();
    }
    auto* block=static_cast<CodecAllocation*>(std::malloc(total));if(!block)allocationFailure();
    std::construct_at(block);block->bytes=bytes;block->owner=current;
    if(current){block->next=current->head;if(block->next)block->next->previous=block;current->head=block;
        current->live+=total;current->peak=std::max(current->peak,current->live);}
    return block+1;
}
void release(void* address) noexcept {
    if(!address)return;auto* block=static_cast<CodecAllocation*>(address)-1;
    if(auto* owner=block->owner){
        if(block->previous)block->previous->next=block->next;else owner->head=block->next;
        if(block->next)block->next->previous=block->previous;
        owner->live-=block->bytes+sizeof(CodecAllocation);
    }
    std::free(block);
}
CodecMemoryScope::CodecMemoryScope(std::uint64_t ceiling,std::uint64_t failAllocation) noexcept {
    previous=current;
    if(current)ledger=current;
    else {ledger=std::construct_at(reinterpret_cast<CodecMemoryLedger*>(storage));ledger->limit=ceiling;ledger->failAt=failAllocation;current=ledger;owns=true;}
}
CodecMemoryScope::~CodecMemoryScope(){
    if(owns){while(ledger->head)release(ledger->head+1);current=previous;std::destroy_at(ledger);}
}
std::uint64_t CodecMemoryScope::peakBytes() const noexcept{return ledger->peak;}
std::uint64_t CodecMemoryScope::liveBytes() const noexcept{return ledger->live;}
std::uint64_t CodecMemoryScope::allocationCount() const noexcept{return ledger->calls;}
bool CodecMemoryScope::failed() const noexcept{return ledger->failed;}
void CodecMemoryScope::releaseFailedAllocations() noexcept {if(ledger->failed)while(ledger->head)release(ledger->head+1);}
bool codecAllocationFailed() noexcept{return current && current->failed;}
}
extern "C" void* marbls_codec_malloc(std::size_t bytes){return marbls::sample::allocate(bytes);}
extern "C" void* marbls_codec_calloc(std::size_t count,std::size_t bytes){
    if(bytes && count>std::numeric_limits<std::size_t>::max()/bytes)marbls::sample::allocationFailure();
    auto total=count*bytes;auto* p=marbls::sample::allocate(total);std::memset(p,0,total);return p;
}
extern "C" void marbls_codec_free(void* p){marbls::sample::release(p);}
extern "C" void* marbls_codec_realloc(void* p,std::size_t bytes){
    if(!bytes){marbls::sample::release(p);return nullptr;}
    auto* result=marbls::sample::allocate(bytes);
    if(p){auto* old=static_cast<marbls::sample::CodecAllocation*>(p)-1;std::memcpy(result,p,std::min(bytes,old->bytes));marbls::sample::release(p);}
    return result;
}
