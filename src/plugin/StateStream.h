// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "state/StateCodec.h"
#include "control/ClockBridge.h"
#include "pluginterfaces/base/ibstream.h"
#include <algorithm>
#include <cstring>
#include <vector>
namespace marbls::plugin {
// Processor and controller accept the same bounded chunk and timing invariants.
// Caller owns a temporary destination; publish only after this returns true.
// Parsing and its bounded scratch allocation are exclusively off audio.
template<class Expired>
bool readStateStream(Steinberg::IBStream& stream,state::PatchState& destination,Expired expired){
    using namespace Steinberg;
    std::vector<std::uint8_t> bytes(state::stateHeaderBytes);
    auto readUntil=[&](std::size_t begin,std::size_t end){
        for(auto at=begin;at<end;){
            if(expired())return false;int32 actual=0;
            const auto count=static_cast<int32>(std::min<std::size_t>(65536,end-at));
            if(stream.read(bytes.data()+at,count,&actual)!=kResultOk || actual<=0 || actual>count)return false;
            at+=actual;
        }return true;
    };
    if(!readUntil(0,bytes.size()) || std::memcmp(bytes.data(),"MMUCSTA1",8)!=0)return false;
    auto word=[&](unsigned at){return std::uint32_t(bytes[at])|(std::uint32_t(bytes[at+1])<<8)|
        (std::uint32_t(bytes[at+2])<<16)|(std::uint32_t(bytes[at+3])<<24);};
    if(word(8)!=state::stateSchema)return false;
    const auto payload=word(12);if(payload>state::maxPayloadBytes)return false;
    bytes.resize(state::stateHeaderBytes+payload);if(!readUntil(state::stateHeaderBytes,bytes.size()))return false;
    std::uint8_t trailing{};int32 actual=0;const auto end=stream.read(&trailing,1,&actual);
    if(actual!=0 || (end!=kResultOk && end!=kResultFalse) || expired())return false;
    if(state::decodeState(bytes,destination)!=state::StateError::None || expired())return false;
    return control::ClockBridge::validSavedClock(destination.working.bridge) &&
        (!destination.replay.revision || control::ClockBridge::validSavedClock(destination.replay.working.bridge));
}
}
