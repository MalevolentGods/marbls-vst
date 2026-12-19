// SPDX-License-Identifier: AGPL-3.0-only
#include "RuntimeDiagnostics.h"
#include <bit>
#include <limits>
#ifdef _WIN32
#include <windows.h>
#else
#include <mach/mach_time.h>
#endif
namespace marbls::plugin {
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
namespace {
bool supportedRate(std::uint32_t r) noexcept {
    return r==44100 || r==48000 || r==88200 || r==96000 || r==176400 || r==192000;
}
}
#ifdef _WIN32
Timebase systemTimebase() noexcept {
    LARGE_INTEGER hz{};
    if (!QueryPerformanceFrequency(&hz) || hz.QuadPart<=0 || hz.QuadPart>UINT32_MAX) return {};
    return {1000000000u,static_cast<std::uint32_t>(hz.QuadPart)};
}
std::uint64_t monotonicTicks() noexcept {
    LARGE_INTEGER value{};
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}
#else
Timebase systemTimebase() noexcept {
    mach_timebase_info_data_t info{};
    if (mach_timebase_info(&info)!=KERN_SUCCESS) return {};
    return {info.numer,info.denom};
}
std::uint64_t monotonicTicks() noexcept { return mach_absolute_time(); }
#endif
bool belowQuarterDeadline(std::uint64_t ticks, Timebase clock, std::uint32_t frames,
                          std::uint32_t rate) noexcept {
    if(!clock.numerator || !clock.denominator || !frames || frames>65536 || !supportedRate(rate)) return false;
    // At most 116 significant bits on the left, 78 on the right.
    using Wide=unsigned __int128;
    return Wide(4)*ticks*clock.numerator*rate < Wide(frames)*clock.denominator*1000000000;
}
TimingToken RuntimeDiagnostics::begin(std::uint64_t tick, std::uint32_t frames,
                                     std::uint32_t rate, EntryKind kind) noexcept {
    if(active_) invalid_.fetch_add(1,std::memory_order_relaxed);
    auto n=begun_.load(std::memory_order_relaxed);
    if(n==std::numeric_limits<std::uint64_t>::max()) {
        invalid_.fetch_add(1,std::memory_order_relaxed); return {};
    }
    active_=n+1; begun_.store(active_,std::memory_order_relaxed);
    return {active_,tick,frames,rate,kind};
}
void RuntimeDiagnostics::end(TimingToken token, std::uint64_t tick) noexcept {
    if(!token.ordinal || token.ordinal!=active_) {
        invalid_.fetch_add(1,std::memory_order_relaxed); return;
    }
    active_=0;
    bool valid=tick>=token.start && clock_.numerator && clock_.denominator &&
        supportedRate(token.rate) && token.frames<=65536 &&
        (token.kind==EntryKind::Process || (token.kind==EntryKind::SetProcessing && token.frames==0));
    TimingSample sample{token.ordinal,tick>=token.start?tick-token.start:0,
                        token.frames,token.rate,token.kind,valid};
    if(!valid) invalid_.fetch_add(1,std::memory_order_relaxed);
    completed_.fetch_add(1,std::memory_order_relaxed);
    histogram_[std::bit_width(sample.ticks)].fetch_add(1,std::memory_order_relaxed);
    if(sample.ticks>maximum_.load(std::memory_order_relaxed)) maximum_.store(sample.ticks,std::memory_order_relaxed);
    auto w=written_.load(std::memory_order_relaxed);
    if(w==std::numeric_limits<std::uint64_t>::max() || w-read_.load(std::memory_order_acquire)>=capacity) {
        lost_.fetch_add(1,std::memory_order_relaxed); return;
    }
    samples_[w%capacity]=sample; written_.store(w+1,std::memory_order_release);
}
bool RuntimeDiagnostics::drain(TimingSample& out) noexcept {
    auto r=read_.load(std::memory_order_relaxed);
    if(r==written_.load(std::memory_order_acquire)) return false;
    out=samples_[r%capacity]; read_.store(r+1,std::memory_order_release); return true;
}
TimingStats RuntimeDiagnostics::stats() const noexcept {
    TimingStats out{begun_.load(std::memory_order_relaxed),completed_.load(std::memory_order_relaxed),
        lost_.load(std::memory_order_relaxed),invalid_.load(std::memory_order_relaxed),maximum_.load(std::memory_order_relaxed)};
    for(std::size_t i=0;i<out.histogram.size();++i) out.histogram[i]=histogram_[i].load(std::memory_order_relaxed);
    return out;
}
void TimingAssessment::observe(const TimingSample& sample) noexcept {
    ++count_;
    valid_ &= sample.valid && sample.ordinal==count_ && clock_.numerator && clock_.denominator &&
        supportedRate(sample.rate) && sample.frames<=65536 &&
        (sample.kind==EntryKind::Process || (sample.kind==EntryKind::SetProcessing && sample.frames==0));
    ++histogram_[std::bit_width(sample.ticks)];
    if(sample.ticks>maximum_) maximum_=sample.ticks;
    if(sample.kind==EntryKind::Process && sample.frames) {
        ++callbacks_;
        if(!belowQuarterDeadline(sample.ticks,clock_,sample.frames,sample.rate))++deadlineFailures_;
    }
}
bool TimingAssessment::complete(const TimingStats& stats) const noexcept {
    return !deadlineFailures_ && samplesComplete(stats);
}
bool TimingAssessment::samplesComplete(const TimingStats& stats) const noexcept {
    return valid_ && count_ && callbacks_ && stats.begun==count_ && stats.completed==count_ &&
        !stats.lost && !stats.invalid && stats.maximum==maximum_ && stats.histogram==histogram_;
}
}
