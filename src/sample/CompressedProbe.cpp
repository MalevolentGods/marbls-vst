// SPDX-License-Identifier: AGPL-3.0-only
#include "CompressedProbe.h"
namespace marbls::sample {
using namespace compressed;
namespace {
struct Frame {unsigned rate{},channels{},bytes{},samples{},version{};};
Frame mp3Header(const unsigned char* b){
    auto h=be(b,4);unsigned version=(h>>19)&3,layer=(h>>17)&3,bitrate=(h>>12)&15,rate=(h>>10)&3;
    if((h&0xffe00000)!=0xffe00000 || (version!=3 && version!=2) || layer!=1 || !bitrate || bitrate==15 || rate==3)return {};
    constexpr unsigned rates[]{44100,48000,32000};
    constexpr unsigned kbps[2][15]{{0,32,40,48,56,64,80,96,112,128,160,192,224,256,320},{0,8,16,24,32,40,48,56,64,80,96,112,128,144,160}};
    const bool low=version==2;unsigned hz=rates[rate]/(low?2:1);
    return {hz,((h>>6)&3)==3?1u:2u,(low?72000u:144000u)*kbps[low][bitrate]/hz+unsigned((h>>9)&1),low?576u:1152u,version};
}
ProbeResult mpeg(const ByteSource& source,CodecInfo info){
    Buffer b{};const auto end=info.dataOffset+info.dataBytes;auto at=info.dataOffset;
    if(info.dataBytes>=10 && read(source,at,b.data(),10) && !std::memcmp(b.data(),"ID3",3)){
        if(b[3]<2 || b[3]>4 || (b[6]|b[7]|b[8]|b[9])&128)return fail(ImportError::Malformed,"Invalid ID3 size or version");
        std::uint64_t size=10;std::uint64_t tag=0;for(unsigned i=6;i<10;++i)tag=(tag<<7)|b[i];size+=tag;
        if(b[3]==4 && (b[5]&16))size+=10;
        if(size>info.dataBytes)return fail(ImportError::Truncated,"ID3 tag exceeds the source");at+=size;
    }
    auto audioEnd=end;
    if(audioEnd-at>=128 && read(source,audioEnd-128,b.data(),3) && !std::memcmp(b.data(),"TAG",3))audioEnd-=128;
    if(audioEnd-at>=32 && read(source,audioEnd-32,b.data(),32) && !std::memcmp(b.data(),"APETAGEX",8)){
        auto size=le(b.data()+12,4);if(size<32 || size>audioEnd-at)return fail(ImportError::Malformed,"Invalid APE tag size");audioEnd-=size;
    }
    auto firstAudio=at;
    std::uint64_t count=0,declared=0;unsigned samples=0;bool xing=false;
    while(at<audioEnd){
        if(source.cancelled())return fail(ImportError::Cancelled,"MP3 probing cancelled");
        if(audioEnd-at<4 || !read(source,at,b.data(),4))return fail(ImportError::Truncated,"Incomplete final MPEG header");
        auto f=mp3Header(b.data());if(!f.bytes)return fail(ImportError::Malformed,"Expected MPEG-1/2 Layer III framing");
        if(f.bytes>audioEnd-at)return fail(ImportError::Truncated,"Incomplete final MPEG frame");
        if(!count){
            info.rate=f.rate;info.channels=f.channels;samples=f.samples;
            if(!read(source,at,b.data(),std::min<std::size_t>(f.bytes,b.size())))return fail(ImportError::IO,"Could not read MPEG metadata");
            unsigned offset=4+(f.version==3?(f.channels==1?17:32):(f.channels==1?9:17));
            if(offset+8<=f.bytes && (!std::memcmp(b.data()+offset,"Xing",4)||!std::memcmp(b.data()+offset,"Info",4))){
                xing=true;firstAudio=at+f.bytes;auto flags=be(b.data()+offset+4,4);offset+=8;
                if(flags&~15u)return fail(ImportError::Malformed,"Invalid Xing flags");
                if(flags&1){if(offset+4>f.bytes)return fail(ImportError::Truncated,"Incomplete Xing frame count");declared=be(b.data()+offset,4);offset+=4;}
                if(flags&2)offset+=4;if(flags&4)offset+=100;if(flags&8)offset+=4;
                if(offset>f.bytes)return fail(ImportError::Truncated,"Incomplete Xing metadata");
                if(offset+24<=f.bytes && (!std::memcmp(b.data()+offset,"LAME",4)||!std::memcmp(b.data()+offset,"Lavf",4)||!std::memcmp(b.data()+offset,"Lavc",4))){
                    auto trim=be(b.data()+offset+21,3);info.priming=trim>>12;info.remainder=trim&4095;info.hasGapless=true;
                }
            }
        }else if(f.rate!=info.rate || f.channels!=info.channels || f.samples!=samples)return fail(ImportError::Unsupported,"MPEG stream changes rate or channel count");
        ++count;at+=f.bytes;
    }
    if(count<=unsigned(xing) || (declared && declared!=count-unsigned(xing)))return fail(ImportError::Decode,"MPEG frame count disagrees with Xing metadata");
    info.encoding=Encoding::Mp3;info.rawFrames=(count-unsigned(xing))*samples;
    if(info.priming+info.remainder>=info.rawFrames)return fail(ImportError::Malformed,"MPEG gapless range is empty or invalid");
    info.frames=info.rawFrames-info.priming-info.remainder;
    #ifdef __APPLE__
    return describeApple(source,info);
#else
    // Exclude tag-only frames and metadata before passing the bounded stream to JUCE.
    info.dataOffset=firstAudio;info.dataBytes=audioEnd-firstAudio;
    if(info.frames>std::uint64_t(info.rate)*300)return fail(ImportError::DurationLimit,"MP3 exceeds 300 seconds");
    if(info.frames>512ull*1024*1024/(4*info.channels))return fail(ImportError::MemoryLimit,"MP3 exceeds 512 MiB");
    return {{},info};
#endif
}
}
ProbeResult probeCompressed(const ByteSource& source){
    Buffer b{};if(source.size>2147483648ull)return fail(ImportError::SourceLimit,"Source file exceeds 2 GiB");
    if(source.size<7 || !read(source,0,b.data(),std::min<std::uint64_t>(12,source.size)))return fail(ImportError::Truncated,"Incomplete compressed audio header");
    CodecInfo info;info.dataBytes=source.size;
    if(!std::memcmp(b.data(),"RIFF",4)){
        if(source.size<12 || std::memcmp(b.data()+8,"WAVE",4) || le(b.data()+4,4)+8!=source.size)return fail(ImportError::Malformed,"Invalid RIFF MPEG container");
        bool format=false,data=false;
        for(std::uint64_t at=12;at<source.size;){
            if(source.size-at<8 || !read(source,at,b.data(),8))return fail(ImportError::Truncated,"Incomplete RIFF MPEG chunk");
            auto size=le(b.data()+4,4),body=at+8;if(size>source.size-body)return fail(ImportError::Truncated,"RIFF MPEG chunk exceeds file");
            if(!std::memcmp(b.data(),"fmt ",4)){if(format || size<16 || !read(source,body,b.data(),16)||le(b.data(),2)!=0x55)return fail(ImportError::Unsupported,"RIFF compressed audio must be MPEG Layer III");format=true;}
            else if(!std::memcmp(b.data(),"data",4)){if(data)return fail(ImportError::Malformed,"Multiple RIFF MPEG payloads");data=true;info.dataOffset=body;info.dataBytes=size;}
            at=body+size+(size&1);if(at>source.size)return fail(ImportError::Truncated,"Missing RIFF chunk padding");
        }
        if(!format||!data)return fail(ImportError::Malformed,"RIFF MPEG lacks format or data");info.container=Container::Wave;return mpeg(source,info);
    }
    // ADTS shares the leading sync bits with MPEG audio.
    if(b[0]==255 && (b[1]&0xf6)==0xf0) {
#ifdef __APPLE__
        return probeAppleContainer(source);
#else
        return fail(ImportError::Unsupported,"Collect AAC as WAV on the Mac before moving the project");
#endif
    }
    if(!std::memcmp(b.data(),"ID3",3) || (b[0]==255 && (b[1]&0xe0)==0xe0)){info.container=Container::Mpeg;return mpeg(source,info);}
#ifdef __APPLE__
    return probeAppleContainer(source);
#else
    return fail(ImportError::Unsupported,"Use WAV, AIFF, FLAC, Ogg Vorbis or MP3, or collect the sample on Mac");
#endif
}
}
