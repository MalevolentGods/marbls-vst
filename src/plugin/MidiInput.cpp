// SPDX-License-Identifier: AGPL-3.0-only
#include "MidiInput.h"
#include <algorithm>
#include <cmath>
namespace marbls::plugin {
using namespace Steinberg;using namespace Steinberg::Vst;
bool MidiInput::begin(IEventList* input,int frames){
    input_=input;frames_=frames;used_=next_=read_=handled_=candidateEvents_=0;
    previous_=-1;hasLookahead_=ready_=false;count_=input?input->getEventCount():0;
    return count_>=0;
}
bool MidiInput::read(){
    ready_=false;candidate_={};candidateEvents_=0;
    // Three normal lane notes per available group; arbitrary duplicate/ignored
    // event floods are bounded by this independent SDK enumeration limit.
    while(hasLookahead_ || (read_<unsigned(count_) && read_<maxReads)){
        Event event{};
        if(hasLookahead_){event=lookahead_;hasLookahead_=false;}
        else {
            if(input_->getEvent(read_++,event)!=kResultOk || event.sampleOffset<0 ||
               event.sampleOffset>=std::max(1,frames_) || event.sampleOffset<previous_)return false;
            previous_=event.sampleOffset;
        }
        if(candidate_.mask && event.sampleOffset!=candidate_.offset){lookahead_=event;hasLookahead_=true;break;}
        int lane=-1;
        if(event.type==Event::kNoteOnEvent && event.busIndex==0 && event.noteOn.channel>=0 && event.noteOn.channel<16 &&
           std::isfinite(event.noteOn.velocity) && event.noteOn.velocity>0 && event.noteOn.velocity<=1){
            if(event.noteOn.pitch==36)lane=0;else if(event.noteOn.pitch==38)lane=1;else if(event.noteOn.pitch==42)lane=2;
        }
        if(lane<0){++handled_;continue;}
        candidate_.offset=event.sampleOffset;candidate_.mask|=std::uint8_t(1u<<lane);candidate_.velocity[lane]=event.noteOn.velocity;++candidateEvents_;
    }
    ready_=candidate_.mask!=0;return true;
}
}
