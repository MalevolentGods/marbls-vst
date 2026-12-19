// SPDX-License-Identifier: AGPL-3.0-only
#include "Codecs.h"
#include "state/MediaIdentity.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace marbls::sample {
namespace {
class Mp3Stream final : public juce::InputStream {
    ByteSource source;
    const std::uint64_t start,length;
    std::uint64_t position{};
public:
    bool failed{};
    Mp3Stream(ByteSource input,const CodecInfo& info)
        : source(input),start(info.dataOffset),length(info.dataBytes) {}
    juce::int64 getTotalLength() override { return length; }
    juce::int64 getPosition() override { return position; }
    bool isExhausted() override { return failed || position==length || source.cancelled(); }
    bool setPosition(juce::int64 value) override {
        if(value<0 || std::uint64_t(value)>length)return false;
        position=value;
        return true;
    }
    int read(void* data,int requested) override {
        if(requested<=0 || isExhausted())return 0;
        auto n=std::min<std::uint64_t>({std::uint64_t(requested),length-position,65536});
        if(!source.read(start+position,{static_cast<std::byte*>(data),n})){failed=true;return 0;}
        position+=n;
        return static_cast<int>(n);
    }
};
}
DecodeResult decodeCompressed(const ByteSource& source,const CodecInfo& info) {
    if(info.encoding!=Encoding::Mp3 || !info.channels || info.channels>2 ||
       !info.frames || info.frames>std::uint64_t(info.rate)*300 ||
       info.frames>512ull*1024*1024/(4*info.channels))
        return {{ImportError::Unsupported,"Invalid MP3 description"},{}};
    auto stream=new Mp3Stream(source,info);
    std::unique_ptr<juce::AudioFormatReader> reader(juce::MP3AudioFormat().createReaderFor(stream,true));
    if(!reader || reader->sampleRate!=info.rate || reader->numChannels!=info.channels || !reader->usesFloatingPointData)
        return {{ImportError::Decode,"MP3 reader disagrees with the frame headers"},{}};
    DecodedAudio audio;
    audio.rate=info.rate;audio.channels=audio.sourceChannels=info.channels;
    audio.frames=info.frames;audio.rawFrames=info.rawFrames;
    audio.priming=info.priming;audio.remainder=info.remainder;
    audio.validStart=info.priming;audio.validEnd=info.priming+info.frames;
    audio.decoder="JUCE MP3 native rate";
    auto& planes=audio.pcm.emplace<FloatPlanes>();
    for(unsigned c=0;c<info.channels;++c)planes[c].resize(info.frames);
    // JUCE estimates duration from the first bitrate. Decode sequentially to
    // the validated packet count so VBR tails aren't silently zero-filled.
    std::array<std::array<float,4096>,2> block;
    int* channels[]{reinterpret_cast<int*>(block[0].data()),reinterpret_cast<int*>(block[1].data())};
    for(std::uint64_t offset=0;offset<audio.rawFrames;) {
        if(source.cancelled())return {{ImportError::Cancelled,"MP3 decoding cancelled"},{}};
        auto n=static_cast<int>(std::min<std::uint64_t>(4096,audio.rawFrames-offset));
        if(!reader->readSamples(channels,info.channels,0,offset,n) || stream->failed)
            return {{ImportError::Decode,"Incomplete MP3 decode"},{}};
        auto first=std::max(offset,audio.validStart),last=std::min(offset+n,audio.validEnd);
        if(first<last)for(unsigned c=0;c<info.channels;++c)
            std::copy_n(block[c].data()+(first-offset),last-first,planes[c].data()+(first-audio.validStart));
        offset+=n;
    }
    if(auto status=state::sanitizePcm(audio,&source);!status)return {status,{}};
    return {{},std::move(audio)};
}
}
