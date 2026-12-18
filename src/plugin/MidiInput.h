// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "pluginterfaces/vst/ivstevents.h"
#include <array>
#include <cstdint>
namespace marbls::plugin {
// Candidate enumeration and accepted groups use fixed storage. Only admission
// calls SDK methods; playback consumes the timestamp-sorted groups by value.
class MidiInput {
public:
    static constexpr unsigned capacity=960,maxReads=3*capacity;
    struct Group {int offset{};std::uint8_t mask{};std::array<float,3> velocity{};};
    Group at(int frame) noexcept {
        if(next_<used_ && groups_[next_].offset==frame)return groups_[next_++];
        return {};
    }
    unsigned remaining() const noexcept{return used_-next_;}
private:
    friend class AutomationTimeline;
    bool begin(Steinberg::Vst::IEventList*,int frames);
    bool read();
    void append() noexcept {groups_[used_++]=candidate_;handled_+=candidateEvents_;ready_=false;}
    std::uint64_t dropped() const noexcept {return std::uint64_t(count_)-handled_;}
    std::array<Group,capacity> groups_{};
    Steinberg::Vst::IEventList* input_{};
    Steinberg::Vst::Event lookahead_{};
    Group candidate_{};
    unsigned used_{},next_{},read_{},handled_{},candidateEvents_{};
    int count_{},frames_{},previous_=-1;
    bool hasLookahead_{},ready_{};
};
}
