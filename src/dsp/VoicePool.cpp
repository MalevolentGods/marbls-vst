// SPDX-License-Identifier: AGPL-3.0-only
#include "VoicePool.h"
#include <algorithm>
#include <cmath>
#include <numbers>
namespace marbls::dsp {
bool Envelope::prepare(std::uint64_t outputFrames,unsigned rate,double fadeInMs,double fadeOutMs) noexcept {
    *this={};if(!outputFrames || !rate || !std::isfinite(fadeInMs) || !std::isfinite(fadeOutMs) ||
        fadeInMs<1 || fadeInMs>100 || fadeOutMs<1 || fadeOutMs>100)return false;
    frames=outputFrames;attack=fadeInMs*rate/1000;release=fadeOutMs*rate/1000;
    if(attack+release>frames){const auto scale=double(frames)/(attack+release);attack*=scale;release*=scale;}return true;
}
double Envelope::value(std::uint64_t frame) const noexcept {
    if(frames<=1 || !frame || frame>=frames-1)return 0;
    if(frame>=attack && frames-1-frame>=release)return 1;
    const auto rising=std::min(1.,double(frame)/attack),falling=std::min(1.,double(frames-1-frame)/release);
    return .5-.5*std::cos(std::numbers::pi*std::min(rising,falling));
}
VoiceAdmission VoicePool::start(const sample::SampleAsset& asset,const control::MappedEvent& event,unsigned rate) noexcept {
    if(event.lane>=3 || event.polyphony<1 || event.polyphony>8 || !event.generation || !std::isfinite(event.velocity) || event.velocity<0 || event.velocity>1 ||
       !std::isfinite(event.levelDb) || event.levelDb<-60 || event.levelDb>0 ||
       !std::isfinite(event.pan) || event.pan<-1 || event.pan>1 || event.source>control::EventSource::Audition)return VoiceAdmission::Invalid;
    Voice staged;
    if(!staged.reader.prepare(asset,event.begin,event.end,event.reverse,rate,event.semitones) ||
       !staged.envelope.prepare(staged.reader.span().outputFrames,rate,event.fadeInMs,event.fadeOutMs))return VoiceAdmission::Invalid;
    if(laneCount(event.lane)>=event.polyphony){if(dropped!=UINT64_MAX)++dropped;return VoiceAdmission::Full;}
    for(unsigned i=event.lane*8;i<(event.lane+1)*8;++i)if(!voices[i].active){
        staged.event=event;staged.rate=rate;staged.channels=static_cast<unsigned>(asset.identity.layout);staged.active=true;voices[i]=staged;
        voices[i].gain.reset(std::pow(10.,event.levelDb/20));voices[i].pan.reset(event.pan);
        return VoiceAdmission::Started;
    }
    if(dropped!=UINT64_MAX)++dropped;return VoiceAdmission::Full;
}
std::array<double,2> VoicePool::render() noexcept {
    std::array<double,2> output{};
    for(auto& voice:voices)if(voice.active){
        auto gain=voice.envelope.value(voice.frame)*voice.event.velocity*voice.gain.next();
        if(voice.releasing){
            gain*=releaseGain(voice);
            ++voice.releaseFrame;
        }
        // Only the source read is grouped. Release, envelope, gain and pan
        // still respond on this exact sample, including across block boundaries.
        const auto index=voice.frame%voice.dry.size();
        if(!index)voice.dry=voice.reader.readFour(voice.frame);
        auto values=voice.dry[index];
        ++voice.frame;
        const auto pan=voice.pan.next();
        if(voice.channels==1){auto mono=values[0];const auto theta=(pan+1)*std::numbers::pi/4;
            if(pan==0)values[0]=values[1]=mono*std::numbers::sqrt2/2;
            else{values[0]=mono*std::cos(theta);values[1]=mono*std::sin(theta);}}
        else if(pan>0)values[0]*=std::cos(pan*std::numbers::pi/2);
        else if(pan<0)values[1]*=std::cos(pan*std::numbers::pi/2);
        output[0]+=values[0]*gain;output[1]+=values[1]*gain;
        if(voice.frame==voice.reader.span().outputFrames || (voice.releasing && voice.releaseFrame>=voice.releaseFrames))voice.active=false;
    }
    return output;
}
double VoicePool::releaseGain(const Voice& voice) noexcept {
    return voice.releaseFrames<=1?0:voice.releaseOrigin*(.5+.5*std::cos(std::numbers::pi*voice.releaseFrame/(voice.releaseFrames-1)));
}
void VoicePool::beginRelease(Voice& voice,double fadeMs) noexcept {
    if(!voice.active || !std::isfinite(fadeMs))return;
    const auto frames=static_cast<unsigned>(std::min<std::uint64_t>(voice.reader.span().outputFrames-voice.frame,
        std::max(1u,static_cast<unsigned>(std::ceil(std::clamp(fadeMs,0.,50.)*voice.rate/1000)))));
    if(voice.releasing && frames>=voice.releaseFrames-voice.releaseFrame)return;
    voice.releaseOrigin=voice.releasing?releaseGain(voice):1;
    voice.releasing=true;voice.releaseFrame=0;
    voice.releaseFrames=frames;
}
void VoicePool::releaseAll(double fadeMs) noexcept {for(auto& voice:voices)beginRelease(voice,fadeMs);}
void VoicePool::releaseGeneration(sample::Generation generation,double fadeMs) noexcept {
    for(auto& voice:voices)if(voice.event.generation==generation)beginRelease(voice,fadeMs);
}
bool VoicePool::relinkGeneration(sample::Generation from,sample::Generation to,const sample::SampleAsset& asset) noexcept {
    if(!from || !to)return false;
    // The caller verified exact playable identity. Preserve each voice's frame,
    // envelope, gain/pan ramps and release progress while rebinding typed planes.
    std::array<SincReader,24> readers;
    for(unsigned i=0;i<voices.size();++i){const auto& v=voices[i];if(v.active && v.event.generation==from)
        if(!readers[i].prepare(asset,v.event.begin,v.event.end,v.event.reverse,v.rate,v.event.semitones))return false;}
    for(unsigned i=0;i<voices.size();++i){auto& v=voices[i];if(v.active && v.event.generation==from){v.reader=readers[i];v.event.generation=to;}}
    return true;
}
void VoicePool::releaseLane(unsigned lane,double fadeMs) noexcept{
    if(lane>=3)return;for(unsigned i=lane*8;i<(lane+1)*8;++i)beginRelease(voices[i],fadeMs);
}
bool VoicePool::setLaneGainPan(unsigned lane,double db,double pan) noexcept{
    if(lane>=3 || !std::isfinite(db) || db<-60 || db>0 || !std::isfinite(pan) || pan<-1 || pan>1)return false;
    const auto gain=std::pow(10.,db/20);
    for(unsigned i=lane*8;i<(lane+1)*8;++i)if(auto& voice=voices[i];voice.active){
        const auto frames=static_cast<unsigned>(std::ceil(voice.rate*.005));voice.gain.set(gain,frames);voice.pan.set(pan,frames);
    }
    return true;
}
unsigned VoicePool::midiCount() const noexcept{unsigned count=0;for(const auto& voice:voices)count+=voice.active && voice.event.source==control::EventSource::Midi;return count;}
void VoicePool::clear() noexcept {for(auto& voice:voices)voice.active=false;dropped=0;}
unsigned VoicePool::activeCount() const noexcept {unsigned count=0;for(auto& voice:voices)count+=voice.active;return count;}
unsigned VoicePool::laneCount(unsigned lane) const noexcept {
    if(lane>=3)return 0;unsigned count=0;for(unsigned i=lane*8;i<(lane+1)*8;++i)count+=voices[i].active;return count;
}
bool VoicePool::references(sample::Generation generation) const noexcept {
    for(auto& voice:voices)if(voice.active && voice.event.generation==generation)return true;return false;
}
unsigned VoicePool::playheads(std::span<Playhead> output) const noexcept {
    unsigned count=0;
    for(const auto& voice:voices)if(voice.active && count<output.size()){
        const auto distance=std::min(double(voice.event.end-voice.event.begin-1),voice.frame*voice.reader.span().step);
        output[count++]={voice.event.generation,voice.event.reverse?voice.event.end-1-distance:voice.event.begin+distance,voice.event.lane};
    }
    return count;
}
}
