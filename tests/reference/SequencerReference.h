// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ReferenceApi.h"
namespace marbls::reference {
struct SchedulerApi {
    void* (*create)(std::uint32_t rate,std::uint32_t seed);
    void (*destroy)(void*);
    // Original drum lane onsets, using raw t gates and the inherited queue.
    void (*sample)(void*,const Parameters&,double ppq,double beatsPerSample,int offset,
                   void* sink,void (*event)(void*,int offset,int lane));
};
SchedulerApi productionScheduler();
}
