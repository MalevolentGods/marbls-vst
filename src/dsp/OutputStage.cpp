// SPDX-License-Identifier: AGPL-3.0-only
#include "OutputStage.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
namespace marbls::dsp {
bool OutputStage::prepare(unsigned rate) noexcept{
    if(rate!=44100 && rate!=48000 && rate!=88200 && rate!=96000 && rate!=176400 && rate!=192000)return false;
    rampFrames=static_cast<unsigned>(std::ceil(rate*.005));gain.reset(gain.target);return true;
}
bool OutputStage::setGainDb(double db) noexcept {
    if(!std::isfinite(db) || db<-60 || db>0)return false;
    gain.set(std::pow(10.,db/20),rampFrames);return true;
}
std::array<double,2> OutputStage::process64(std::array<double,2> input) noexcept {
    const auto amplitude=gain.next();
    for(auto& value:input){
        if(!std::isfinite(value)){value=0;nonfinite=true;continue;}
        const auto scaled=value*amplitude;if(std::abs(scaled)>ceiling)limited=true;
        value=ceiling*std::tanh(scaled/ceiling);
        if(!std::isfinite(value)){value=0;nonfinite=true;}
        else value=std::clamp(value,-ceiling,ceiling);
    }
    return input;
}
std::array<float,2> OutputStage::process32(std::array<double,2> input) noexcept {
    const auto result=process64(input);
    constexpr auto rounded=static_cast<float>(ceiling);
    constexpr auto maximum=double(rounded)<=ceiling?rounded:std::bit_cast<float>(std::bit_cast<std::uint32_t>(rounded)-1);
    return {std::clamp(static_cast<float>(result[0]),-maximum,maximum),std::clamp(static_cast<float>(result[1]),-maximum,maximum)};
}
}
