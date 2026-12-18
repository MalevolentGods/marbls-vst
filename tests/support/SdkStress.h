// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "TestHarness.h"
#include "Vst3Harness.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <thread>
#include <time.h>

namespace marbls::test {
// Fixed S01 workload. The worker owns only run(), including its scheduling policy.
// Loading, memory preparation, teardown and file writes stay on the calling thread.
struct SdkStress {
    static constexpr unsigned rate = 48000, block = 128;
    static constexpr unsigned playing = 21 * rate / block, calls = 22 * rate / block;
    struct Stamp {
        uint64_t index, target, wake, before, start, end, after, cpuStart, cpuEnd;
        size_t first, last;
    };
    static_assert(sizeof(Stamp) == 11 * 8);
    std::vector<Stamp> stamps = std::vector<Stamp>(calls);
    std::vector<float> audio = std::vector<float>(calls * block * 2);
    Steinberg::Vst::ParameterChanges changes{3};
    mach_timebase_info_data_t timebase{};
    uint32_t period{}, policyBefore{}, policyAfter{};

    uint64_t offset(unsigned n) const {
        // Convert absolute frame positions, without accumulating rounding errors.
        const __uint128_t ns = __uint128_t(n) * block * 1000000000;
        return ns * timebase.denom / (uint64_t(rate) * timebase.numer);
    }

    void play(Vst3Harness& host, std::string_view mode) {
        REQUIRE(mach_timebase_info(&timebase) == KERN_SUCCESS && timebase.numer && timebase.denom);
        REQUIRE(offset(1) >= 4 && offset(1) <= UINT32_MAX);
        period = offset(1);
        const char* failure = nullptr;
        std::thread worker([&] { failure = run(host, mode); });
        worker.join();
        host.data().inputParameterChanges = nullptr;
        host.data().processContext = nullptr;
        if (failure) throw std::runtime_error(failure);
    }

private:
    bool readPolicy(thread_t thread, bool realtime, uint32_t& computation) const {
        thread_time_constraint_policy_data_t policy{};
        mach_msg_type_number_t count = THREAD_TIME_CONSTRAINT_POLICY_COUNT;
        boolean_t fallback = FALSE;
        if (thread_policy_get(thread, THREAD_TIME_CONSTRAINT_POLICY,
                              reinterpret_cast<thread_policy_t>(&policy), &count, &fallback) != KERN_SUCCESS
            || count != THREAD_TIME_CONSTRAINT_POLICY_COUNT || (!fallback) != realtime) return false;
        if (!realtime) return true;
        computation = policy.computation;
        // Darwin clamps a request below half the constraint to half the constraint.
        return policy.period == period && policy.constraint == period && computation == period / 2;
    }

    const char* run(Vst3Harness& host, std::string_view mode) {
        using namespace Steinberg;
        using namespace Steinberg::Vst;
        const auto thread = pthread_mach_thread_np(pthread_self());
        const bool realtime = mode == "realtime";
        if (realtime) {
            thread_time_constraint_policy_data_t policy{period, period / 4, period, TRUE};
            if (thread_policy_set(thread, THREAD_TIME_CONSTRAINT_POLICY,
                                  reinterpret_cast<thread_policy_t>(&policy),
                                  THREAD_TIME_CONSTRAINT_POLICY_COUNT) != KERN_SUCCESS)
                return "Mach time constraint rejected";
        }
        if (!readPolicy(thread, realtime, policyBefore)) return "unexpected initial scheduling policy";
        const auto epoch = mach_absolute_time() + period;
        for (unsigned i = 0; i < calls; ++i) {
            auto& stamp = stamps[i];
            stamp.index = i;
            if (mode != "burst") {
                stamp.target = epoch + offset(i);
                kern_return_t status;
                do { status = mach_wait_until(stamp.target); } while (status == KERN_ABORTED);
                if (status != KERN_SUCCESS) return "Mach wait failed";
            }
            stamp.wake = mach_absolute_time();
            ProcessContext context{};
            context.sampleRate = rate;
            context.tempo = 120;
            context.projectTimeSamples = std::min(i, playing) * block;
            context.projectTimeMusic = context.projectTimeSamples * 2. / rate;
            context.state = ProcessContext::kTempoValid | ProcessContext::kProjectTimeMusicValid;
            host.data().processContext = &context;
            host.data().inputParameterChanges = nullptr;
            if (i < playing) {
                context.state |= ProcessContext::kPlaying;
                // The pinned SDK reserves three queues with five points each at construction.
                changes.clearQueue();
                for (int lane = 0; lane < 3; ++lane) {
                    int32 index = 0;
                    auto* queue = changes.addParameterData(0x305 + 32 * lane, index);
                    if (!queue) return "missing pitch automation queue";
                    for (unsigned k : {0u, block - 1}) {
                        const double pitch = (lane - 1) * 12 + (lane == 2 ? -24. : 12.)
                                             * ((i * block + k) / (60. * rate));
                        if (queue->addPoint(k, (pitch + 24) / 48, index) != kResultOk)
                            return "pitch automation failed";
                    }
                }
                host.data().inputParameterChanges = &changes;
            }
            if (pthread_cpu_number_np(&stamp.first)) return "missing entry CPU";
            stamp.before = mach_absolute_time();
            stamp.cpuStart = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
            stamp.start = mach_absolute_time();
            const auto result = host.process(block);
            stamp.end = mach_absolute_time();
            stamp.cpuEnd = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
            stamp.after = mach_absolute_time();
            if (pthread_cpu_number_np(&stamp.last)) return "missing exit CPU";
            if (result != kResultOk) return "SDK processing failed";
            for (unsigned frame = 0; frame < block; ++frame)
                for (unsigned channel = 0; channel < 2; ++channel)
                    audio[(i * block + frame) * 2 + channel] = host.sample32(channel, frame);
        }
        if (!readPolicy(thread, realtime, policyAfter)) return "unexpected final scheduling policy";
        return nullptr;
    }
};
} // namespace marbls::test
