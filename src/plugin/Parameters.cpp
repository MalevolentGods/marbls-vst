// SPDX-License-Identifier: AGPL-3.0-only
#include "Parameters.h"
#include <cmath>
#include <initializer_list>
namespace marbls::plugin {
namespace {
constexpr Parameter continuous(ParamId id, std::string_view key, std::string_view title,
                               double low, double high, double initial, std::string_view unit = {}) {
    return {id,key,title,unit,low,high,initial};
}
constexpr Parameter choice(ParamId id, std::string_view key, std::string_view title,
                          std::initializer_list<std::string_view> labels, double initial) {
    auto p=continuous(id,key,title,0,labels.size()-1,initial);
    for(auto label:labels) {p.choiceValues[p.choiceCount]=p.choiceCount;p.choices[p.choiceCount++]=label;}
    return p;
}
constexpr auto table = [] {
    std::array<Parameter,parameterCount> result{};
    std::size_t i=0;
    result[i++]=continuous(0x100,"rate","Rate",-60,60,0);
    result[i++]=choice(0x101,"clockRange","Clock Range",{"Slow /4","Normal","Fast x4"},1);
    result[i++]=choice(0x102,"rhythmModel","Rhythm Model",{"Coin toss","Clusters","Drums","Independent","Divider","Three states","Markov"},0);
    result[i++]=continuous(0x103,"rhythmBias","Rhythm Bias",0,1,.5);
    result[i++]=continuous(0x104,"jitter","Jitter",0,1,0);
    result[i++]=continuous(0x105,"dejaVu","Deja Vu",0,1,.5);
    auto loop=choice(0x106,"loopLength","Loop Length",{"1","2","3","4","5","6","7","8","10","12","14","16"},8);
    loop.minimum=1;loop.maximum=16;loop.choiceValues={1,2,3,4,5,6,7,8,10,12,14,16};result[i++]=loop;
    result[i++]=choice(0x107,"rhythmMemory","Rhythm Memory",{"Off","On","Locked"},0);
    result[i++]=choice(0x108,"xMemory","X Memory",{"Off","On","Locked"},0);
    result[i++]=continuous(0x109,"spread","Spread",0,1,.5);
    result[i++]=continuous(0x10a,"xBias","X Bias",0,1,.5);
    result[i++]=continuous(0x10b,"steps","Steps",0,1,.65);
    result[i++]=choice(0x10c,"xRange","X Range",{"0 to 2 V","0 to 5 V","-5 to 5 V"},2);
    result[i++]=choice(0x10d,"diversity","Diversity",{"Identical","Bump","Tilt"},0);
    result[i++]=choice(0x10e,"scale","Scale",{"Major","Minor","Pentatonic","Pelog","Bhairav","Shri"},0);
    result[i++]=choice(0x10f,"xClock","X Clock",{"Each t output","All from t1","All from t2","All from t3"},0);
    result[i++]=choice(0x200,"triggerSource","Trigger Source",{"Host","MIDI"},0);
    result[i++]=choice(0x201,"restartMode","Restart Mode",{"Repeatable","Fresh"},0);
    result[i++]=continuous(0x202,"outputDb","Output",-60,0,-12,"dB");
    result[i++]=continuous(0x203,"fadeInMs","Fade In",1,100,5,"ms");
    result[i++]=continuous(0x204,"fadeOutMs","Fade Out",1,100,5,"ms");
    auto bypass=choice(0x205,"bypass","Bypass",{"Off","On"},0);bypass.bypass=true;result[i++]=bypass;
    for(unsigned lane=0;lane<3;++lane) {
        const ParamId base=0x300+lane*0x20;
        result[i++]=choice(base,"enabled","Enabled",{"Off","On"},lane==1);
        result[i++]=continuous(base+1,"levelDb","Level",-60,0,0,"dB");
        result[i++]=continuous(base+2,"pan","Pan",-1,1,0,"fraction");
        result[i++]=continuous(base+3,"position","Position",0,1,.5,"fraction");
        result[i++]=continuous(base+4,"positionAmount","Position Amount",0,1,1,"fraction");
        result[i++]=continuous(base+5,"transpose","Transpose",-24,24,0,"semitones");
        result[i++]=continuous(base+6,"pitchAmount","Pitch Amount",0,1,0,"fraction");
        result[i++]=continuous(base+7,"length","Length",.01,1,1,"fraction");
        result[i++]=continuous(base+8,"lengthAmount","Length Amount",0,1,0,"fraction");
        result[i++]=choice(base+9,"direction","Direction",{"Forward","Reverse"},0);
        result[i++]=continuous(base+10,"reverseAmount","Reverse Amount",0,1,0,"fraction");
    }
    // Append new descriptors to preserve legacy automation endpoint indices.
    for(unsigned lane=0;lane<3;++lane){
        auto p=choice(0x30b+lane*0x20,"polyphony","Polyphony",{"1","2","3","4","5","6","7","8"},8);
        p.minimum=1;p.maximum=8;p.choiceValues={1,2,3,4,5,6,7,8};result[i++]=p;
    }
    for(unsigned lane=0;lane<3;++lane){
        result[i++]=choice(0x30c+lane*0x20,"triggerMode","Trigger Mode",{"Rhythm","Beat","Random"},0);
        auto p=choice(0x30d+lane*0x20,"beatInterval","Beat Interval",{"1/8","1/4","1/2","1","2","4"},1);
        p.minimum=.125;p.maximum=4;p.choiceValues={.125,.25,.5,1,2,4};p.unit="beats";result[i++]=p;
    }
    return result;
}();
// Invert the actual descriptor order, including the appended lane fields.
// Zero denotes a gap. No search or lazy initialization on the audio thread.
constexpr auto indexById=[] {
    std::array<std::uint8_t,0x400> indices{};
    for(std::size_t i=0;i<table.size();++i){
        auto& entry=indices.at(table[i].id);
        if(entry)throw "duplicate parameter ID";
        entry=static_cast<std::uint8_t>(i+1);
    }
    return indices;
}();
bool valid(const Parameter& p, double physical) noexcept {
    if(!std::isfinite(physical) || physical<p.minimum || physical>p.maximum) return false;
    if(!p.choiceCount) return true;
    for(unsigned i=0;i<p.choiceCount;++i) if(physical==p.choiceValues[i]) return true;
    return false;
}
}
std::span<const Parameter> parameters() noexcept { return table; }
std::optional<std::size_t> parameterIndex(ParamId id) noexcept {
    if(id>=indexById.size() || !indexById[id])return {};
    return indexById[id]-1;
}
const Parameter* findParameter(ParamId id) noexcept {
    const auto index=parameterIndex(id);return index ? &table[*index] : nullptr;
}
std::optional<double> toNormalized(ParamId id, double physical) noexcept {
    const auto* p=findParameter(id);if(!p || !valid(*p,physical)) return {};
    if(p->choiceCount) for(unsigned i=0;i<p->choiceCount;++i)
        if(p->choiceValues[i]==physical) return double(i)/(p->choiceCount-1);
    return (physical-p->minimum)/(p->maximum-p->minimum);
}
std::optional<double> toPhysical(ParamId id, double normalized) noexcept {
    const auto* p=findParameter(id);
    if(!p || !std::isfinite(normalized) || normalized<0 || normalized>1) return {};
    if(p->choiceCount) return p->choiceValues[static_cast<unsigned>(std::floor(normalized*(p->choiceCount-1)+.5))];
    return p->minimum+normalized*(p->maximum-p->minimum);
}
ParameterValues defaultParameters() noexcept {
    ParameterValues values;
    for(std::size_t i=0;i<table.size();++i) values.values[i]=table[i].defaultValue;
    return values;
}
bool validParameters(const ParameterValues& values) noexcept {
    for(std::size_t i=0;i<table.size();++i) if(!valid(table[i],values.values[i])) return false;
    return true;
}
bool setParameter(ParameterValues& values, ParamId id, double physical) noexcept {
    const auto index=parameterIndex(id);if(!index || !valid(table[*index],physical)) return false;
    values.values[*index]=physical;return true;
}
}
