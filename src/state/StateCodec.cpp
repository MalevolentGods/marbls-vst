// SPDX-License-Identifier: AGPL-3.0-only
#include "StateCodec.h"
#include "MediaPath.h"
#include "control/MarblesEngine.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <type_traits>
namespace marbls::state {
std::uint32_t stateChecksum(std::span<const std::uint8_t> bytes) noexcept {
    std::uint32_t crc=0xffffffff;
    for(auto byte:bytes) {
        crc^=byte;
        for(unsigned bit=0;bit<8;++bit) crc=(crc>>1)^(0xedb88320u & (0u-(crc&1u)));
    }
    return ~crc;
}
bool validUtf8(std::string_view text) noexcept {
    std::size_t i=0;
    while(i<text.size()) {
        const auto first=static_cast<std::uint8_t>(text[i++]);
        if(!first) return false;
        if(first<0x80) continue;
        unsigned remaining;std::uint32_t code,minimum;
        if(first>=0xc2 && first<=0xdf) {remaining=1;code=first&0x1f;minimum=0x80;}
        else if(first>=0xe0 && first<=0xef) {remaining=2;code=first&0xf;minimum=0x800;}
        else if(first>=0xf0 && first<=0xf4) {remaining=3;code=first&7;minimum=0x10000;}
        else return false;
        if(remaining>text.size()-i) return false;
        while(remaining--) {
            const auto next=static_cast<std::uint8_t>(text[i++]);
            if((next&0xc0)!=0x80) return false;
            code=(code<<6)|(next&0x3f);
        }
        if(code<minimum || code>0x10ffff || (code>=0xd800 && code<=0xdfff)) return false;
    }
    return true;
}
namespace {
template<bool Read> struct Archive {
    std::span<const std::uint8_t> input;
    std::span<std::uint8_t> output;
    bool counting=false;
    std::size_t position=0;
    StateError error=StateError::None;
    void fail(StateError reason) noexcept {if(error==StateError::None)error=reason;}
    template<class... T> void operator()(T&... values) noexcept {(field(values),...);}
    template<class T> void scalar(T& value) noexcept {
        using V=std::remove_cv_t<T>;
        static_assert(sizeof(V)<=8);
        if(error!=StateError::None) return;
        const auto limit=Read ? input.size() : counting ? maxPayloadBytes : output.size();
        if(position>limit || sizeof(V)>limit-position) {fail(Read ? StateError::Truncated : StateError::TooLarge);return;}
        std::uint64_t bits=0;
        if constexpr(!Read) {
            if constexpr(std::is_same_v<V,float>)bits=std::bit_cast<std::uint32_t>(value);
            else if constexpr(std::is_same_v<V,double>)bits=std::bit_cast<std::uint64_t>(value);
            else bits=static_cast<std::uint64_t>(value);
        }
        for(unsigned i=0;i<sizeof(V);++i) {
            if constexpr(Read) bits|=std::uint64_t(input[position++])<<(8*i);
            else {if(!counting)output[position]=std::uint8_t(bits>>(8*i));++position;}
        }
        if constexpr(Read) {
            if constexpr(std::is_same_v<V,float>)value=std::bit_cast<float>(std::uint32_t(bits));
            else if constexpr(std::is_same_v<V,double>)value=std::bit_cast<double>(bits);
            else if constexpr(std::is_same_v<V,bool>) {if(bits>1)fail(StateError::InvalidValue);value=bits!=0;}
            else value=static_cast<V>(bits);
        }
        if constexpr(std::is_floating_point_v<V>) if(!std::isfinite(value))fail(StateError::InvalidValue);
    }
    template<class T> void field(T& v) noexcept {
        using V=std::remove_cv_t<T>;
        if(error!=StateError::None)return;
        if constexpr(std::is_arithmetic_v<V> || std::is_enum_v<V>) scalar(v);
        else if constexpr(requires {v.view();}) {
            std::uint32_t length=v.size;scalar(length);
            if(error!=StateError::None)return;
            if(length>v.bytes.size()) {fail(StateError::InvalidText);return;}
            if constexpr(Read)v.size=length;
            for(std::uint32_t i=0;i<length;++i)scalar(v.bytes[i]);
            if(!validUtf8(v.view()))fail(StateError::InvalidText);
        } else if constexpr(std::is_same_v<V,plugin::ParameterValues>) {
            std::uint32_t count=plugin::parameterCount;scalar(count);
            if(count!=plugin::parameterCount) {fail(StateError::InvalidValue);return;}
            if constexpr(Read)v=plugin::defaultParameters();
            std::uint64_t seen=0;
            for(std::size_t i=0;i<count;++i) {
                plugin::ParamId id=plugin::parameters()[i].id;scalar(id);
                double value=Read ? 0 : v.values[i];scalar(value);
                if constexpr(Read) {
                    const auto index=plugin::parameterIndex(id);
                    if(!index || (seen&(1ull<<*index)) || !plugin::setParameter(v,id,value)) {fail(StateError::InvalidValue);return;}
                    seen|=1ull<<*index;
                }
            }
        } else if constexpr(std::is_same_v<V,SampleIdentity>) {
            (*this)(v.schema,v.audio,v.rate,v.frames,v.layout);
        } else if constexpr(std::is_same_v<V,SourceProvenance>) {
            (*this)(v.originalFile,v.originalBytes,v.container,v.codec,v.decoder,v.osBuild,v.bits,v.originalChannels,
                    v.selectedChannels,v.priming,v.remainder,v.rawFrames,v.validStart,v.validFrames,v.sanitized);
        } else if constexpr(std::is_same_v<V,MediaReference>) {
            (*this)(v.kind,v.location,v.rootHint,v.referencedFile,v.playable,v.storage,v.payloadOffset,v.payloadBytes);
        } else if constexpr(std::is_same_v<V,Region>) {
            (*this)(v.start,v.end);
        } else if constexpr(std::is_same_v<V,SliceMap>) {
            (*this)(v.requested,v.count,v.revision);
            if(v.count>64) {fail(StateError::InvalidValue);return;}
            for(std::uint32_t i=0;i<=v.count;++i)field(v.boundaries[i]);
        } else if constexpr(std::is_same_v<V,GeneratorArchive>) {
            (*this)(v.version,v.size);
            if(v.version!=1) {fail(StateError::UnsupportedVersion);return;}
            if(v.size>v.bytes.size()) {fail(StateError::InvalidEngine);return;}
            for(std::uint32_t i=0;i<v.size;++i)field(v.bytes[i]);
        } else if constexpr(std::is_same_v<V,DelayedControlFrame>) {
            (*this)(v.dueSample,v.nativeTick,v.ordinal,v.volts,v.gates);
        } else if constexpr(std::is_same_v<V,ClockBridgeState>) {
            (*this)(v.nativeTick,v.hostSample,v.nextOrdinal,v.t,v.x,v.ppq,v.partialCount,v.delayHead,v.delayCount,
                    v.latency,v.previousGates,v.delayed);
            field(v.automationEndpoints);
            (*this)(v.hostRate,v.tempo,v.lastPpq,v.contextValid);
        } else if constexpr(std::is_same_v<V,BeatLaneState>) {
            (*this)(v.nextPpq,v.interval,v.mode,v.armed);
        } else if constexpr(std::is_same_v<V,BeatState>) {
            (*this)(v.random,v.lanes,v.latestX,v.pending,v.head,v.expectedPpq,v.running);
        } else if constexpr(std::is_same_v<V,WorkingPattern>) {
            (*this)(v.engine,v.initialRestart,v.bridge,v.seedSequence,v.actionOrdinal,v.completedRevision,v.latestSeed);
            (*this)(v.beat,v.initialBeat);
        } else if constexpr(std::is_same_v<V,CapturedPattern>) {
            field(v.present);
            if(v.present){(*this)(v.sample,v.region,v.slices,v.controls,v.restart,v.seedSequence,v.actionOrdinal,v.revision,v.latestSeed,v.factoryScales);
                field(v.beatRestart);}
        } else if constexpr(std::is_same_v<V,PendingIntent>) {
            (*this)(v.revision,v.kind,v.parameter,v.value,v.seed,v.folded);
        } else if constexpr(std::is_same_v<V,ReplayTarget>) {
            (*this)(v.revision,v.seedSequence,v.actionOrdinal,v.latestSeed,v.region,v.slices,v.controls,v.captured);
        } else if constexpr(std::is_same_v<V,CaptureReplay>) {
            field(v.revision);
            if(v.revision){
                (*this)(v.sample,v.region,v.slices,v.controls,v.working,v.targetCount);
                if(v.targetCount>v.targets.size()){fail(StateError::InvalidValue);return;}
                for(unsigned i=0;i<v.targetCount;++i)field(v.targets[i]);
            }
        } else if constexpr(std::is_same_v<V,PatchState>) {
            (*this)(v.schema,v.algorithm,v.factoryScales);
            if(v.schema!=1 || v.algorithm!=1 || v.factoryScales!=1) {fail(StateError::UnsupportedVersion);return;}
            (*this)(v.hasSample,v.sample,v.provenance,v.media,v.region,v.slices,
                    v.controls,v.working,v.captured,v.acceptedRevision,v.completedRevision,v.supersededRevision,v.pendingResetRevision,v.pendingIntentCount);
            if(v.pendingIntentCount>32) {fail(StateError::InvalidValue);return;}
            for(std::uint32_t i=0;i<v.pendingIntentCount;++i)field(v.pendingIntents[i]);
            field(v.replay);
        } else {
            for(auto& item:v)field(item); // Fixed std::array fields; never a serialized arbitrary count.
        }
    }
};
bool validEngine(const GeneratorArchive& archive) noexcept {
    if(archive.version!=1 || archive.size==0 || archive.size>archive.bytes.size())return false;
    control::EngineSnapshot snapshot;snapshot.size=archive.size;
    std::copy_n(archive.bytes.begin(),archive.size,snapshot.bytes.begin());
    control::MarblesEngine staging;return staging.restore(snapshot);
}
bool safeRelative(std::string_view path) noexcept {
    if(path.empty() || path.front()=='/' || path.find_first_of(":\\")!=path.npos)return false;
    while(!path.empty()) {
        const auto separator=path.find('/');const auto component=path.substr(0,separator);
        if(component.empty() || component=="." || component=="..")return false;
        if(separator==std::string_view::npos)return true;
        path.remove_prefix(separator+1);if(path.empty())return false;
    }
    return false;
}
StateError validate(const PatchState& p) noexcept {
    if(p.schema!=1 || p.algorithm!=1 || p.factoryScales!=1 || p.working.engine.version!=1 ||
       p.working.initialRestart.version!=1 || (p.captured.present &&
       (p.captured.restart.version!=1 || p.captured.factoryScales!=1)))return StateError::UnsupportedVersion;
    if(!validPatchValues(p))return StateError::InvalidValue;
    if(p.acceptedRevision-std::max({p.completedRevision,p.supersededRevision,p.pendingResetRevision})!=p.pendingIntentCount)return StateError::InvalidValue;
    if(!validEngine(p.working.engine) || !validEngine(p.working.initialRestart) ||
       (p.captured.present && !validEngine(p.captured.restart)))return StateError::InvalidEngine;
    if(p.replay.revision){
        if(!validEngine(p.replay.working.engine) || !validEngine(p.replay.working.initialRestart))return StateError::InvalidEngine;
        for(unsigned i=0;i<p.replay.targetCount;++i)if(p.replay.targets[i].captured.present && !validEngine(p.replay.targets[i].captured.restart))return StateError::InvalidEngine;
    }
    if(p.hasSample) {
        const auto location=p.media.location.view();
        if(p.media.kind==ReferenceKind::ProjectRelative) {
            if(!safeRelative(location) || (!p.media.rootHint.view().empty() && !savedAbsolutePath(p.media.rootHint.view())))return StateError::InvalidValue;
        } else if(!savedAbsolutePath(location))return StateError::InvalidValue;
        const auto& source=p.provenance;
        if(source.originalBytes>2147483648ull || source.originalChannels>8 || source.bits>64 ||
           source.validStart>source.rawFrames || source.validFrames>source.rawFrames-source.validStart ||
           source.priming>source.rawFrames || source.remainder>source.rawFrames-source.priming)return StateError::InvalidValue;
        if(source.originalChannels)for(unsigned i=0;i<static_cast<unsigned>(p.sample.layout);++i)
            if(source.selectedChannels[i]>=source.originalChannels)return StateError::InvalidValue;
    }
    for(auto gate:p.working.bridge.t)if(gate>7)return StateError::InvalidValue;
    for(auto gate:p.working.bridge.x)if(gate>7)return StateError::InvalidValue;
    return StateError::None;
}
std::uint32_t get32(std::span<const std::uint8_t> bytes,std::size_t offset) noexcept {
    std::uint32_t value=0;for(unsigned i=0;i<4;++i)value|=std::uint32_t(bytes[offset+i])<<(8*i);return value;
}
void put32(std::span<std::uint8_t> bytes,std::size_t offset,std::uint32_t value) noexcept {
    for(unsigned i=0;i<4;++i)bytes[offset+i]=std::uint8_t(value>>(8*i));
}
}
EncodedState encodeState(const PatchState& state,std::span<std::uint8_t> destination) noexcept {
    const auto validation=validate(state);if(validation!=StateError::None)return {validation,0};
    Archive<false> measure;measure.counting=true;measure.field(state);
    // PRN1 is optional display metadata. Restore the saved controls directly,
    // even if the User file or factory definition has changed.
    constexpr std::uint32_t presetTag=0x314e5250;
    if(state.presetName.size)measure(presetTag,state.presetName);
    if(measure.error!=StateError::None)return {measure.error,0};
    const std::size_t referenceExtension=state.media.referencedBytes?12:0;
    if(measure.position>maxPayloadBytes-referenceExtension || destination.size()<stateHeaderBytes+measure.position+referenceExtension)return {StateError::TooLarge,0};
    const auto payload=destination.subspan(stateHeaderBytes,measure.position+referenceExtension);
    Archive<false> writer;writer.output=payload;writer.field(state);
    // RFL1 carries a known referenced-file length; zero means unspecified.
    // Unknown extensions remain rejected within the current envelope version.
    if(referenceExtension){put32(payload,writer.position,0x314c4652);put32(payload,writer.position+4,std::uint32_t(state.media.referencedBytes));put32(payload,writer.position+8,std::uint32_t(state.media.referencedBytes>>32));}
    writer.position+=referenceExtension;
    if(state.presetName.size)writer(presetTag,state.presetName);
    // All sizes/values were checked before touching the caller's buffer.
    const char magic[]="MMUCSTA1";std::copy_n(magic,8,destination.begin());
    put32(destination,8,stateSchema);put32(destination,12,static_cast<std::uint32_t>(payload.size()));
    put32(destination,16,stateChecksum(payload));
    return {StateError::None,stateHeaderBytes+payload.size()};
}
StateError decodeState(std::span<const std::uint8_t> bytes,PatchState& destination) noexcept {
    if(bytes.size()<stateHeaderBytes)return StateError::Truncated;
    if(std::memcmp(bytes.data(),"MMUCSTA1",8)!=0)return StateError::Magic;
    if(get32(bytes,8)!=stateSchema)return StateError::UnsupportedVersion;
    const auto length=get32(bytes,12);if(length>maxPayloadBytes)return StateError::TooLarge;
    if(bytes.size()-stateHeaderBytes<length)return StateError::Truncated;
    if(bytes.size()-stateHeaderBytes>length)return StateError::TrailingBytes;
    const auto payload=bytes.subspan(stateHeaderBytes,length);
    if(get32(bytes,16)!=stateChecksum(payload))return StateError::Checksum;
    PatchState staged;
    Archive<true> reader;reader.input=payload;reader.field(staged);
    if(reader.error!=StateError::None)return reader.error;
    if(payload.size()-reader.position>=12 && get32(payload,reader.position)==0x314c4652){
        staged.media.referencedBytes=std::uint64_t(get32(payload,reader.position+4))|(std::uint64_t(get32(payload,reader.position+8))<<32);
        if(!staged.media.referencedBytes)return StateError::InvalidValue;
        reader.position+=12;
    }
    if(reader.position!=payload.size()){
        if(payload.size()-reader.position<8 || get32(payload,reader.position)!=0x314e5250)return StateError::TrailingBytes;
        reader.position+=4;
        reader.field(staged.presetName);
        if(reader.error!=StateError::None)return reader.error;
        if(!staged.presetName.size || reader.position!=payload.size())return StateError::TrailingBytes;
    }
    const auto validation=validate(staged);if(validation!=StateError::None)return validation;
    destination=staged;return StateError::None;
}
}
