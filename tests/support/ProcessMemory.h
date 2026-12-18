// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "TestHarness.h"
#include <mach/mach.h>
#include <sys/resource.h>
#include <algorithm>
#include <cstdint>
namespace marbls::test {
struct ProcessMemory {
    std::uint64_t resident{},footprint{},lifetimePeak{};
    static ProcessMemory read(){
        task_vm_info_data_t info{};mach_msg_type_number_t count=TASK_VM_INFO_COUNT;
        REQUIRE(::task_info(::mach_task_self(),TASK_VM_INFO,reinterpret_cast<task_info_t>(&info),&count)==KERN_SUCCESS);
        rusage usage{};REQUIRE(::getrusage(RUSAGE_SELF,&usage)==0);
        return {info.resident_size,info.phys_footprint,std::uint64_t(usage.ru_maxrss)};
    }
};
struct MemoryObservation {
    ProcessMemory baseline=ProcessMemory::read(),peak=baseline,after=baseline;
    std::uint64_t observations=1;
    void sample(){after=ProcessMemory::read();++observations;peak.resident=std::max(peak.resident,after.resident);
        peak.footprint=std::max(peak.footprint,after.footprint);peak.lifetimePeak=std::max(peak.lifetimePeak,after.lifetimePeak);}
    void report(std::string_view name,std::uint64_t accountedPeak,std::uint64_t accountedSteady){sample();
        constexpr bool instrumented=
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
            true;
#else
            false;
#endif
        std::cout<<"MEMORY case="<<name<<" instrumented="<<instrumented<<" observations="<<observations
            <<" accounted_peak="<<accountedPeak<<" accounted_steady="<<accountedSteady
            <<" baseline_resident="<<baseline.resident<<" observed_peak_resident="<<peak.resident<<" final_resident="<<after.resident
            <<" resident_delta="<<(peak.resident>=baseline.resident?peak.resident-baseline.resident:0)
            <<" baseline_footprint="<<baseline.footprint<<" observed_peak_footprint="<<peak.footprint
            <<" process_lifetime_peak_resident="<<peak.lifetimePeak<<'\n';
        // Sanitizer quarantine/shadow storage is reported, not confused with a
        // production process budget. Allocator ceilings are asserted in all runs.
        if(!instrumented){REQUIRE(peak.resident-baseline.resident<=1536ull*1024*1024);REQUIRE(after.resident<=baseline.resident+768ull*1024*1024);}
    }
};
}
