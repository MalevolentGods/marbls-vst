// SPDX-License-Identifier: AGPL-3.0-only
#include "SequencerReference.h"
#include "Sequencer.h"
namespace marbls::reference {
namespace {
struct Scheduler { cobbles::Sequencer engine; cobbles::Settings settings; };
}
SchedulerApi productionScheduler() {
    return {
        [](std::uint32_t rate,std::uint32_t seed)->void* {
            auto* s=new Scheduler; s->engine.prepare(rate); s->settings.seed=seed;
            for(int i=0;i<3;++i) { s->settings.notes[i]=false; s->settings.drums[i]=true; }
            return s;
        },
        [](void* v){delete static_cast<Scheduler*>(v);},
        [](void* v,const Parameters& source,double ppq,double beats,int offset,
           void* sink,void (*event)(void*,int,int)) {
            auto& s=*static_cast<Scheduler*>(v); auto& p=s.settings.engine;
#define COPY(field) p.field=source.field
            COPY(clock); COPY(model); COPY(range); COPY(length); COPY(tDeja); COPY(xDeja);
            COPY(rate); COPY(bias); COPY(jitter); COPY(width); COPY(widthRandom); COPY(deja);
            COPY(xRange); COPY(diversity); COPY(scale); COPY(xClock); COPY(spread); COPY(xBias);
            COPY(steps); COPY(external); COPY(yRange); COPY(yDivision); COPY(ySpread); COPY(yBias); COPY(ySteps);
#undef COPY
            struct Sink { void* context; void (*event)(void*,int,int); } output{sink,event};
            cobbles::MidiSink midi{&output,[](void* ctx,int pos,std::uint8_t status,std::uint8_t note,std::uint8_t velocity) {
                if((status&0xf0)!=0x90 || !velocity) return;
                int lane=note==36?0:note==38?1:note==42?2:-1;
                auto& out=*static_cast<Sink*>(ctx); if(lane>=0) out.event(out.context,pos,lane);
            }};
            s.engine.begin(s.settings,true,false,0,midi); s.engine.advance(ppq,beats,offset,midi);
        }};
}
}
