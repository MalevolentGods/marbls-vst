// SPDX-License-Identifier: AGPL-3.0-only
#include "MediaIdentity.h"
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <CommonCrypto/CommonDigest.h>
#endif
#include <bit>
#include <cmath>
#include <limits>
#include <string_view>

namespace marbls::state {
namespace {
using sample::ImportError;
using sample::ImportStatus;
ImportStatus shape(const sample::DecodedAudio& a) noexcept {
    SampleIdentity id;id.rate=a.rate;id.frames=a.frames;
    if(a.channels<1 || a.channels>2 || a.sourceChannels<a.channels || a.sourceChannels>8)
        return {ImportError::Malformed,"Invalid playable channel layout"};
    id.layout=a.channels==1?Layout::Mono:Layout::LeftRight;
    if(!validSample(id))return {ImportError::DurationLimit,"Audio rate or duration exceeds the supported limits"};
    if(!std::visit([&](const auto& p){return p[0].size()==a.frames && p[1].size()==(a.channels==2?a.frames:0);},a.pcm))
        return {ImportError::Malformed,"PCM planes do not match the declared frame count"};
    return {};
}
class Sha256 {
#ifdef _WIN32
    BCRYPT_HASH_HANDLE handle{};
    bool okay{};
public:
    Sha256() noexcept {
        okay = BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE,&handle,nullptr,0,nullptr,0,0)>=0;
    }
    Sha256(const Sha256&)=delete;
    ~Sha256() { if (handle) BCryptDestroyHash(handle); }
    void add(const void* data,std::size_t bytes) noexcept {
        auto input=static_cast<PUCHAR>(const_cast<void*>(data));
        okay = okay && bytes<=65536 && BCryptHashData(handle,input,static_cast<ULONG>(bytes),0)>=0;
    }
    bool finish(Digest& result) noexcept {
        return okay && BCryptFinishHash(handle,result.data(),static_cast<ULONG>(result.size()),0)>=0;
    }
#else
    CC_SHA256_CTX context_{};
    bool okay_{};
public:
    Sha256() noexcept : okay_(CC_SHA256_Init(&context_)==1) {}
    void add(const void* data,std::size_t bytes) noexcept {
        // All callers supply a bounded buffer no larger than 64 KiB.
        okay_ &= bytes<=65536 && CC_SHA256_Update(&context_,data,static_cast<CC_LONG>(bytes))==1;
    }
    bool finish(Digest& result) noexcept { return okay_ && CC_SHA256_Final(result.data(),&context_)==1; }
#endif
    template<class T> void little(T value) noexcept {
        std::array<std::uint8_t,sizeof(T)> bytes{};
        for(unsigned i=0;i<bytes.size();++i)bytes[i]=std::uint8_t(value>>(8*i));
        add(bytes.data(),bytes.size());
    }
};
}
ImportStatus sanitizePcm(sample::DecodedAudio& a,const sample::ByteSource* cancellation) noexcept {
    if(auto status=shape(a);!status)return status;
    if(cancellation && cancellation->cancelled())return {ImportError::Cancelled,"PCM analysis cancelled"};
    if(auto* planes=std::get_if<sample::FloatPlanes>(&a.pcm)) {
        std::uint64_t visited=0;
        for(unsigned channel=0;channel<a.channels;++channel) for(auto& value:(*planes)[channel]) {
            if((visited++%8192)==0 && cancellation && cancellation->cancelled())
                return {ImportError::Cancelled,"PCM analysis cancelled"};
            if(!std::isfinite(value)) {
                if(a.sanitized==std::numeric_limits<std::uint64_t>::max())return {ImportError::Malformed,"Sanitization count overflow"};
                value=0;++a.sanitized;a.warnings|=sample::nonFiniteWarning;
            } else if(value==0)value=0; // Canonical positive zero; preserve finite overs.
        }
    }
    return {};
}
IdentityResult identifyAudio(sample::DecodedAudio& audio,const sample::ByteSource* cancellation) noexcept {
    if(cancellation && cancellation->cancelled())return {{ImportError::Cancelled,"Audio identity cancelled"},{}};
    if(auto status=sanitizePcm(audio,cancellation);!status)return {status,{}};
    Sha256 hash;constexpr std::string_view marker="MMUCS_AUDIO_ID_V1";
    hash.add(marker.data(),marker.size());hash.little(std::uint32_t(1));hash.little(audio.rate);
    hash.little(audio.channels);hash.little(audio.frames);hash.little(std::uint8_t(audio.channels==1?Layout::Mono:Layout::LeftRight));
    // Pack a fixed 64 KiB interleaved float64 block; no full sample copy.
    std::array<std::uint8_t,65536> buffer{};std::size_t used=0;
    auto integer=std::get_if<sample::IntegerPlanes>(&audio.pcm);
    auto floating=std::get_if<sample::FloatPlanes>(&audio.pcm);
    for(std::uint64_t frame=0;frame<audio.frames;++frame) {
        for(unsigned channel=0;channel<audio.channels;++channel) {
            double value=integer?(*integer)[channel][frame]/2147483648.:double((*floating)[channel][frame]);
            if(value==0)value=0;
            auto bits=std::bit_cast<std::uint64_t>(value);
            for(unsigned b=0;b<8;++b)buffer[used++]=std::uint8_t(bits>>(8*b));
            if(used==buffer.size()) {
                if(cancellation && cancellation->cancelled())return {{ImportError::Cancelled,"Audio identity cancelled"},{}};
                hash.add(buffer.data(),used);used=0;
            }
        }
    }
    if(used)hash.add(buffer.data(),used);
    IdentityResult result;result.identity.rate=audio.rate;result.identity.frames=audio.frames;
    result.identity.layout=audio.channels==1?Layout::Mono:Layout::LeftRight;
    if(!hash.finish(result.identity.audio))return {{ImportError::Decode,"SHA-256 failed"},{}};
    if(cancellation && cancellation->cancelled())return {{ImportError::Cancelled,"Audio identity cancelled"},{}};
    return result;
}
FileDigestResult hashFile(const sample::ByteSource& source) noexcept {
    if(source.size>2147483648ull)return {{ImportError::SourceLimit,"Source file exceeds 2 GiB"},{},0};
    if(source.cancelled())return {{ImportError::Cancelled,"File hashing cancelled"},{},0};
    Sha256 hash;std::array<std::byte,65536> buffer{};
    for(std::uint64_t offset=0;offset<source.size;) {
        auto n=static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(),source.size-offset));
        if(!source.read(offset,std::span(buffer.data(),n)))
            return {{source.cancelled()?ImportError::Cancelled:ImportError::IO,"File hashing could not read the complete source"},{},0};
        hash.add(buffer.data(),n);offset+=n;
    }
    FileDigestResult result;result.bytes=source.size;
    if(!hash.finish(result.digest))return {{ImportError::Decode,"SHA-256 failed"},{},0};
    if(source.cancelled())return {{ImportError::Cancelled,"File hashing cancelled"},{},0};
    return result;
}
ProvenanceResult describeSource(const sample::CodecInfo& info,const sample::DecodedAudio& audio,
                               const FileDigestResult& file,std::string_view osBuild) noexcept {
    if(!file.status)return {file.status,{}};
    if(auto status=shape(audio);!status)return {status,{}};
    if(!file.bytes || file.bytes>2147483648ull || info.rate!=audio.rate || info.channels!=audio.sourceChannels ||
       (info.depth && info.depth!=audio.depth) || audio.validStart>audio.validEnd ||
       audio.validEnd>audio.rawFrames || audio.validEnd-audio.validStart!=audio.frames)
        return {{ImportError::Malformed,"Source provenance disagrees with decoded audio"},{}};
    constexpr std::array<std::string_view,7> containers{"WAVE","AIFF/AIFF-C","FLAC","Ogg","MPEG","MP4/M4A","ADTS"};
    constexpr std::array<std::string_view,7> encodings{"integer PCM","float PCM","FLAC","Vorbis","MPEG Layer III","AAC","ALAC"};
    auto container=static_cast<unsigned>(info.container),encoding=static_cast<unsigned>(info.encoding);
    if(container>=containers.size() || encoding>=encodings.size() || !audio.decoder || !audio.decoder[0] || osBuild.empty())
        return {{ImportError::Malformed,"Source decoder or platform identity is missing"},{}};
    ProvenanceResult result;auto& p=result.provenance;
    if(!p.container.set(containers[container]) || !p.codec.set(encodings[encoding]) ||
       !p.decoder.set(audio.decoder) || !p.osBuild.set(osBuild))
        return {{ImportError::Malformed,"Source provenance text exceeds its bound"},{}};
    p.originalFile=file.digest;p.originalBytes=file.bytes;p.bits=audio.depth;p.originalChannels=audio.sourceChannels;
    p.selectedChannels={0,audio.channels==2?1u:0u};p.priming=audio.priming;p.remainder=audio.remainder;
    p.rawFrames=audio.rawFrames;p.validStart=audio.validStart;p.validFrames=audio.frames;p.sanitized=audio.sanitized;
    return result;
}
}
