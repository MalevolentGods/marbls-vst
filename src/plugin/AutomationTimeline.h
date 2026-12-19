// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Parameters.h"
#include "MidiInput.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include <array>
namespace marbls::plugin {
// Fixed storage shared with the host-input budget. SDK calls occur only during
// bounded admission; per-sample evaluation never calls back into the host.
class AutomationTimeline {
public:
    static constexpr unsigned capacity=960;
    void setLiveOutput(bool enabled) noexcept {liveOutput_=enabled;}
    struct Applied {std::uint64_t changed=0;bool bypassOn=false;};
    bool admit(Steinberg::Vst::IParameterChanges*,int frames,unsigned available=capacity,
               Steinberg::Vst::IEventList* events=nullptr);
    MidiInput& midi() noexcept{return midi_;}
    void begin(const ParameterValues&,const std::array<double,parameterCount>& endpoints) noexcept;
    Applied apply(int frame,ParameterValues&) noexcept;
    void saveEndpoints(const ParameterValues&,std::array<double,parameterCount>& endpoints) const noexcept;
    unsigned used() const noexcept{return used_;}
    std::uint64_t dropped() const noexcept{return dropped_;}
private:
    static constexpr std::uint16_t none=UINT16_MAX;
    struct Point {int offset=0;double normalized=0;std::uint16_t next=none;};
    struct Track {std::uint16_t first=none,last=none,next=none;int leftOffset=-1;double leftValue=0,currentValue=0;};
    int outputStart_=0;
    struct Cursor {
        Steinberg::Vst::IParamValueQueue* queue=nullptr;
        int count=0,index=0,previous=-1,offset=0;double normalized=0;bool ready=false;
    };
    std::array<Point,capacity> points_{};
    std::array<Track,parameterCount> tracks_{};
    std::array<Cursor,parameterCount> cursors_{};
    std::uint64_t active_=0,dropped_=0;
    unsigned used_=0;
    bool liveOutput_=false;
    MidiInput midi_;
    bool read(Cursor&,int frames);
    void append(unsigned,Cursor&) noexcept;
};
}
