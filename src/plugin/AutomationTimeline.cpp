// SPDX-License-Identifier: AGPL-3.0-only
#include "AutomationTimeline.h"
#include <algorithm>
#include <bit>
#include <cmath>
namespace marbls::plugin {
using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
double physical(const Parameter& d,double normalized) noexcept{
    return d.choiceCount?d.choiceValues[unsigned(std::floor(normalized*(d.choiceCount-1)+.5))]:d.minimum+normalized*(d.maximum-d.minimum);
}
double normalized(const Parameter& d,double value) noexcept{
    if(d.choiceCount){for(unsigned i=0;i<d.choiceCount;++i)if(d.choiceValues[i]==value)return double(i)/(d.choiceCount-1);return 0;}
    return (value-d.minimum)/(d.maximum-d.minimum);
}
double matchingEndpoint(const Parameter& d,double value,double previous) noexcept{
    // Preserve the exact host-normalized endpoint, whose low bits can be lost by
    // physical conversion. An accepted editor command supersedes it when its
    // current physical value differs; enums retain their canonical stepped value.
    if(!d.choiceCount && std::isfinite(previous) && previous>=0 && previous<=1 && physical(d,previous)==value)return previous;
    return normalized(d,value);
}
}
bool AutomationTimeline::read(Cursor& c,int frames){
    c.ready=false;if(c.index>=c.count)return true;
    if(c.queue->getPoint(c.index,c.offset,c.normalized)!=kResultOk || c.offset<0 || c.offset>=std::max(1,frames) ||
       c.offset<c.previous || !std::isfinite(c.normalized) || c.normalized<0 || c.normalized>1)return false;
    c.previous=c.offset;c.ready=true;return true;
}
void AutomationTimeline::append(unsigned index,Cursor& c) noexcept{
    auto& track=tracks_[index];const auto slot=std::uint16_t(used_++);points_[slot]={c.offset,c.normalized,none};
    if(track.last!=none)points_[track.last].next=slot;else track.first=slot;
    track.last=slot;active_|=std::uint64_t(1)<<index;c.ready=false;++c.index;
}
bool AutomationTimeline::admit(IParameterChanges* input,int frames,unsigned available,IEventList* events){
    used_=0;active_=dropped_=0;tracks_={};cursors_={};
    if(frames<0 || frames>65536 || available>capacity)return false;
    if(!midi_.begin(events,frames))return false;
    const auto count=input?input->getParameterCount():0;if(count<0 || count>int(parameterCount))return false;
    std::uint64_t total=0;
    // Inspect every bounded header before reading ordinary points. Unknown or
    // duplicate IDs cannot hide a later bypass queue behind an unbounded scan.
    for(int i=0;i<count;++i){auto* queue=input->getParameterData(i);if(!queue)return false;
        const auto index=parameterIndex(queue->getParameterId());if(!index || cursors_[*index].queue)return false;
        auto& c=cursors_[*index];c.queue=queue;c.count=queue->getPointCount();if(c.count<0)return false;total+=unsigned(c.count);
    }
    const auto bypass=*parameterIndex(static_cast<ParamId>(ParameterId::Bypass));auto& safety=cursors_[bypass];
    if(unsigned(safety.count)>available)return false; // Cannot represent safety: fail silent.
    for(int i=0;i<safety.count;++i){if(!read(safety,frames))return false;append(bypass,safety);}
    if(used_<available){
        for(unsigned i=0;i<parameterCount;++i)if(i!=bypass && cursors_[i].count && !read(cursors_[i],frames))return false;
        if(!midi_.read())return false;
        // A fixed 64-way merge admits earliest timestamps, then numeric IDs,
        // independent of host queue enumeration. At most 960 points plus one
        // lookahead per known queue are read; unread excess cannot reach DSP.
        while(used_+midi_.used_<available){unsigned selected=parameterCount;
            for(unsigned i=0;i<parameterCount;++i)if(cursors_[i].ready &&
                (selected==parameterCount || cursors_[i].offset<cursors_[selected].offset ||
                 (cursors_[i].offset==cursors_[selected].offset && parameters()[i].id<parameters()[selected].id)))selected=i;
            // Automation wins equal-offset ties; MIDI groups follow in input order.
            if(midi_.ready_ && (selected==parameterCount || midi_.candidate_.offset<cursors_[selected].offset)){
                midi_.append();if(used_+midi_.used_<available && !midi_.read())return false;
            }else{
                if(selected==parameterCount)break;auto& c=cursors_[selected];append(selected,c);
                if(used_+midi_.used_<available && !read(c,frames))return false;
            }
        }
    }
    // Live's sparse Output updates have no explicit left point. Reproduce
    // the 128-frame reference partition within larger host buffers, so a
    // lone update does not interpolate over earlier partitions. Explicit
    // segments and VST3 ramp endpoints at the last frame remain untouched.
    outputStart_=0;
    if(liveOutput_ && total==used_){
        constexpr int quantum=128;
        auto& output=tracks_[*parameterIndex(static_cast<ParamId>(ParameterId::OutputDb))];
        if(output.first!=none && output.first==output.last){
            const auto offset=points_[output.first].offset;
            if(offset<frames-1)outputStart_=offset-offset%quantum;
        }
    }
    dropped_=total-used_+midi_.dropped();return true;
}
void AutomationTimeline::begin(const ParameterValues& values,const std::array<double,parameterCount>& endpoints) noexcept{
    auto active=active_;const auto descriptors=parameters();
    while(active){const auto i=std::countr_zero(active);active&=active-1;auto& t=tracks_[i];
        t.next=t.first;
        t.leftOffset=descriptors[i].id==static_cast<ParamId>(ParameterId::OutputDb)?outputStart_-1:-1;
        t.currentValue=t.leftValue=matchingEndpoint(descriptors[i],values.values[i],endpoints[i]);
    }
}
AutomationTimeline::Applied AutomationTimeline::apply(int frame,ParameterValues& values) noexcept{
    Applied result;auto active=active_;const auto descriptors=parameters();
    while(active){const auto i=std::countr_zero(active);active&=active-1;auto& t=tracks_[i];const auto& descriptor=descriptors[i];
        while(t.next!=none && points_[t.next].offset<=frame){const auto& point=points_[t.next];
            t.leftOffset=point.offset;t.leftValue=point.normalized;t.next=point.next;
            if(descriptor.bypass && point.normalized>=.5)result.bypassOn=true;
        }
        double normalized=t.leftValue;
        if(!descriptor.choiceCount && t.next!=none && frame>t.leftOffset){const auto& next=points_[t.next];
            normalized+=(next.normalized-t.leftValue)*double(frame-t.leftOffset)/double(next.offset-t.leftOffset);
        }
        normalized=std::clamp(normalized,0.,1.);
        t.currentValue=normalized;const auto value=physical(descriptor,normalized);
        if(values.values[i]!=value){values.values[i]=value;result.changed|=std::uint64_t(1)<<i;}
    }
    return result;
}
void AutomationTimeline::saveEndpoints(const ParameterValues& values,std::array<double,parameterCount>& endpoints) const noexcept{
    const auto descriptors=parameters();
    for(unsigned i=0;i<parameterCount;++i)endpoints[i]=matchingEndpoint(descriptors[i],values.values[i],
        (active_&(std::uint64_t(1)<<i))?tracks_[i].currentValue:endpoints[i]);
}
}
