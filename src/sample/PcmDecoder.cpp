// SPDX-License-Identifier: AGPL-3.0-only
#include "Codecs.h"
#include "state/MediaIdentity.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <bit>
#include <cstring>
#include <memory>
namespace marbls::sample {
namespace {
// A small canonical header prevents arbitrary source metadata from being loaded
// by JUCE. Audio bytes are still read from the original held, bounded descriptor.
class PcmView final : public juce::InputStream {
    ByteSource source_;
    CodecInfo info_;
    std::array<std::byte,96> header_{};
    std::size_t headerBytes_{};
    std::uint64_t position_{},length_{};
    bool* destroyed_;
    void tag(const char* value) {std::memcpy(header_.data()+headerBytes_,value,4);headerBytes_+=4;}
    void number(std::uint64_t value,unsigned bytes,bool little) {
        for(unsigned i=0;i<bytes;++i)header_[headerBytes_++]=std::byte(value>>(8*(little?i:bytes-i-1)));
    }
public:
    bool failed{};
    PcmView(const ByteSource& source,const CodecInfo& info,bool& destroyed)
        :source_(source),info_(info),destroyed_(&destroyed) {
        const bool wave=info.container==Container::Wave;
        const bool aifc=!wave && (info.littleEndian || info.encoding==Encoding::FloatPcm);
        tag(wave?"RIFF":"FORM");number(0,4,wave);tag(wave?"WAVE":aifc?"AIFC":"AIFF");
        if(wave) {
            tag("fmt ");number(16,4,true);number(info.encoding==Encoding::FloatPcm?3:1,2,true);
            number(info.channels,2,true);number(info.rate,4,true);
            auto align=info.channels*(info.containerDepth/8);number(std::uint64_t(info.rate)*align,4,true);
            number(align,2,true);number(info.containerDepth,2,true);tag("data");number(info.dataBytes,4,true);
        } else {
            if(aifc) {tag("FVER");number(4,4,false);number(0xa2805140,4,false);}
            tag("COMM");number(aifc?24:18,4,false);number(info.channels,2,false);
            number(info.frames,4,false);number(info.containerDepth,2,false);
            unsigned exponent=std::bit_width(info.rate)-1;
            number(16383+exponent,2,false);number(std::uint64_t(info.rate)<<(63-exponent),8,false);
            if(aifc) {tag(info.encoding==Encoding::FloatPcm?"fl32":"sowt");number(0,2,false);}
            tag("SSND");number(info.dataBytes+8,4,false);number(0,8,false);
        }
        length_=headerBytes_+info.dataBytes+(info.dataBytes&1);
        auto size=length_-8;
        for(unsigned i=0;i<4;++i)header_[4+i]=std::byte(size>>(8*(wave?i:3-i)));
    }
    ~PcmView() override {*destroyed_=true;}
    juce::int64 getTotalLength() override {return static_cast<juce::int64>(length_);}
    juce::int64 getPosition() override {return static_cast<juce::int64>(position_);}
    bool isExhausted() override {return position_==length_;}
    bool setPosition(juce::int64 at) override {
        if(at<0 || static_cast<std::uint64_t>(at)>length_) {failed=true;return false;}
        position_=static_cast<std::uint64_t>(at);return true;
    }
    int read(void* destination,int requested) override {
        if(requested<=0)return 0;
        auto wanted=std::min<std::uint64_t>(static_cast<unsigned>(requested),length_-position_);
        auto* output=static_cast<std::byte*>(destination);std::size_t done=0;
        while(done<wanted) {
            if(source_.cancelled()) {failed=true;break;}
            if(position_<headerBytes_) {
                auto n=std::min<std::uint64_t>(wanted-done,headerBytes_-position_);
                std::memcpy(output+done,header_.data()+position_,n);position_+=n;done+=n;
            } else if(position_<headerBytes_+info_.dataBytes) {
                auto n=std::min<std::uint64_t>({wanted-done,headerBytes_+info_.dataBytes-position_,65536});
                if(!source_.read(info_.dataOffset+position_-headerBytes_,std::span(output+done,n))) {failed=true;break;}
                position_+=n;done+=n;
            } else {output[done++]=std::byte{};++position_;}
        }
        return static_cast<int>(done);
    }
};
}
DecodeResult decodePcm(const ByteSource& source,const CodecInfo& info) {
    if((info.container!=Container::Wave && info.container!=Container::Aiff) ||
       (info.encoding!=Encoding::IntegerPcm && info.encoding!=Encoding::FloatPcm) ||
       !info.rate || info.rate>192000 || !info.frames || info.frames>std::uint64_t(info.rate)*300 ||
       !info.channels || info.channels>2 || !info.containerDepth || info.containerDepth>32 ||
       info.containerDepth%8 || info.dataBytes!=info.frames*info.channels*(info.containerDepth/8) ||
       info.dataOffset>source.size || info.dataBytes>source.size-info.dataOffset)
        return {{ImportError::Malformed,"Invalid prepared PCM description"},{}};
    bool destroyed=false;
    auto* stream=new PcmView(source,info,destroyed);
    std::unique_ptr<juce::AudioFormatReader> reader;
    try {
        if(info.container==Container::Wave)reader.reset(juce::WavAudioFormat().createReaderFor(stream,true));
        else reader.reset(juce::AiffAudioFormat().createReaderFor(stream,true));
    } catch(...) {if(!destroyed)delete stream;throw;}
    if(!reader) {
        if(!destroyed)delete stream;
        return {{ImportError::Decode,"JUCE could not open the validated PCM stream"},{}};
    }
    if(reader->sampleRate!=info.rate || reader->numChannels!=info.channels || reader->bitsPerSample!=info.containerDepth ||
       reader->lengthInSamples!=static_cast<juce::int64>(info.frames) || reader->usesFloatingPointData!=(info.encoding==Encoding::FloatPcm))
        return {{ImportError::Decode,"PCM decoder attributes disagree with the validated container"},{}};
    DecodedAudio audio;audio.rate=info.rate;audio.channels=audio.sourceChannels=info.channels;audio.depth=info.depth;
    audio.frames=audio.rawFrames=audio.validEnd=info.frames;audio.decoder="JUCE 9.0.6 strict PCM view";
    if(info.encoding==Encoding::FloatPcm)audio.pcm=FloatPlanes{};
    std::visit([&](auto& planes){for(unsigned c=0;c<audio.channels;++c)planes[c].resize(audio.frames);},audio.pcm);
    for(std::uint64_t frame=0;frame<audio.frames;) {
        if(source.cancelled())return {{ImportError::Cancelled,"PCM decoding cancelled"},{}};
        auto count=static_cast<int>(std::min<std::uint64_t>(4096,audio.frames-frame));
        std::array<int*,2> destinations{};
        std::visit([&](auto& planes){for(unsigned c=0;c<audio.channels;++c)destinations[c]=reinterpret_cast<int*>(planes[c].data()+frame);},audio.pcm);
        if(!reader->read(destinations.data(),audio.channels,static_cast<juce::int64>(frame),count,false) || stream->failed)
            return {{source.cancelled()?ImportError::Cancelled:ImportError::Decode,"PCM source could not be read completely"},{}};
        frame+=count;
    }
    if(auto status=state::sanitizePcm(audio,&source);!status)return {status,{}};
    return {{},std::move(audio)};
}
}
