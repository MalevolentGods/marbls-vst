// SPDX-License-Identifier: AGPL-3.0-only
#include "Codecs.h"
#include "CodecMemory.h"
#include <algorithm>
#include <cstring>
#include <new>
namespace marbls::sample {
namespace {
using Bytes=std::span<const std::byte>;
std::uint64_t number(Bytes b,bool little) {
    std::uint64_t n=0;
    if(little)for(std::size_t i=0;i<b.size();++i)n|=std::uint64_t(std::to_integer<unsigned>(b[i]))<<(8*i);
    else for(auto x:b)n=(n<<8)|std::to_integer<unsigned>(x);
    return n;
}
bool tag(Bytes b,const char* text) {return b.size()>=4 && std::memcmp(b.data(),text,4)==0;}
ProbeResult fail(ImportError error,const char* message) {return {{error,message},{}};}
ProbeResult limits(CodecInfo info,bool optionalCount=false) {
    if(info.rate<1 || info.rate>192000)return fail(ImportError::Unsupported,"Source sample rate must be at most 192 kHz");
    if(!info.channels || info.channels>(info.container==Container::Flac?8u:2u))
        return fail(ImportError::Unsupported,"Only mono/stereo is supported; multichannel FLAC selects front L/R");
    if(!optionalCount && !info.frames)return fail(ImportError::Malformed,"Audio contains no playable frames");
    if(info.frames>std::uint64_t(info.rate)*300)return fail(ImportError::DurationLimit,"Audio exceeds 300 seconds");
    if(info.frames>512ull*1024*1024/(4*std::min(info.channels,2u)))return fail(ImportError::MemoryLimit,"Decoded audio exceeds 512 MiB");
    return {{},info};
}
ProbeResult pcm(const ByteSource& source,bool wave) {
    std::array<std::byte,64> buffer{};
    if(!source.read(0,std::span(buffer.data(),12)))return fail(ImportError::Truncated,"Incomplete audio container header");
    Bytes header(buffer.data(),12);
    const bool aifc=!wave && tag(header.subspan(8),"AIFC");
    if(wave ? !tag(header.subspan(8),"WAVE") : (!aifc && !tag(header.subspan(8),"AIFF")))
        return fail(ImportError::Unsupported,"Unsupported RIFF/FORM media type");
    const auto end=8+number(header.subspan(4,4),wave);
    if(end>source.size)return fail(ImportError::Truncated,"Declared container length exceeds the source");
    if(end!=source.size || end<12)return fail(ImportError::Malformed,"Container length does not match the source");
    CodecInfo info;info.container=wave?Container::Wave:Container::Aiff;info.littleEndian=wave;
    bool format=false,data=false,version=false,fact=false;
    std::uint64_t declaredFrames=0,factFrames=0,blockSize=0;
    unsigned align=0;
    for(std::uint64_t at=12;at<end;) {
        if(source.cancelled())return fail(ImportError::Cancelled,"Audio probing cancelled");
        if(end-at<8 || !source.read(at,std::span(buffer.data(),8)))return fail(ImportError::Truncated,"Incomplete audio chunk header");
        auto bytes=number(Bytes(buffer.data()+4,4),wave);auto payload=at+8;
        if(bytes>end-payload)return fail(ImportError::Truncated,"Audio chunk length exceeds its container");
        std::array<std::byte,4> name{};std::copy_n(buffer.begin(),4,name.begin());
        const auto prefix=static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(),bytes));
        if(prefix && !source.read(payload,std::span(buffer.data(),prefix)))return fail(ImportError::IO,"Could not read audio chunk");
        Bytes b(buffer.data(),prefix);
        if(wave && tag(name,"fmt ")) {
            if(format || bytes<16)return fail(ImportError::Malformed,"Missing or duplicate WAVE format fields");
            format=true;auto encoding=number(b.subspan(0,2),true);
            info.channels=number(b.subspan(2,2),true);info.rate=number(b.subspan(4,4),true);
            auto byteRate=number(b.subspan(8,4),true);align=number(b.subspan(12,2),true);
            info.depth=info.containerDepth=number(b.subspan(14,2),true);
            if(encoding==0xfffe) {
                if(bytes<40 || number(b.subspan(16,2),true)<22)return fail(ImportError::Malformed,"Incomplete extensible WAVE format");
                auto validBits=number(b.subspan(18,2),true),mask=number(b.subspan(20,4),true);
                constexpr unsigned char guidTail[]{0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71};
                if(std::memcmp(b.data()+28,guidTail,12)!=0)return fail(ImportError::Unsupported,"Unsupported extensible WAVE subtype");
                encoding=number(b.subspan(24,4),true);
                if(!validBits || validBits>info.depth)return fail(ImportError::Malformed,"Invalid WAVE valid-bit count");
                info.depth=validBits;
                if(mask && !((info.channels==1 && (mask==1 || mask==4)) || (info.channels==2 && mask==3)))
                    return fail(ImportError::Unsupported,"WAVE channel layout is not mono or ordered left/right");
            }
            if(encoding!=1 && encoding!=3)return fail(ImportError::Unsupported,"Unsupported compressed WAVE codec");
            info.encoding=encoding==1?Encoding::IntegerPcm:Encoding::FloatPcm;
            if((info.depth!=8 && info.depth!=16 && info.depth!=24 && info.depth!=32) ||
               (info.containerDepth!=8 && info.containerDepth!=16 && info.containerDepth!=24 && info.containerDepth!=32) ||
               (encoding==3 && (info.depth!=32 || info.containerDepth!=32)))
                return fail(ImportError::Unsupported,"Unsupported WAVE PCM depth");
            if(!info.channels || align!=info.channels*(info.containerDepth/8) || byteRate!=std::uint64_t(info.rate)*align)
                return fail(ImportError::Malformed,"WAVE byte rate or frame alignment is inconsistent");
            info.unsigned8=info.containerDepth==8;
        } else if(wave && tag(name,"data")) {
            if(data)return fail(ImportError::Malformed,"Multiple WAVE data chunks are not supported");
            data=true;info.dataOffset=payload;info.dataBytes=bytes;
        } else if(wave && tag(name,"fact")) {
            if(fact || bytes<4)return fail(ImportError::Malformed,"Invalid WAVE fact count");
            fact=true;factFrames=number(b.first(4),true);
        } else if(!wave && tag(name,"COMM")) {
            if(format || bytes<(aifc?23u:18u))return fail(ImportError::Malformed,"Incomplete or duplicate AIFF COMM chunk");
            format=true;info.channels=number(b.first(2),false);declaredFrames=number(b.subspan(2,4),false);
            info.depth=info.containerDepth=number(b.subspan(6,2),false);
            auto exponent=number(b.subspan(8,2),false),mantissa=number(b.subspan(10,8),false);
            if(exponent<16383 || exponent>16400 || !(mantissa&(1ull<<63)))return fail(ImportError::Unsupported,"AIFF sample rate is not a supported positive integer");
            auto shift=63-(exponent-16383);
            if(mantissa&((1ull<<shift)-1))return fail(ImportError::Unsupported,"Fractional AIFF sample rates are unsupported");
            info.rate=static_cast<std::uint32_t>(mantissa>>shift);
            if(aifc) {
                if(23+std::to_integer<unsigned>(b[22])>bytes)return fail(ImportError::Malformed,"AIFF-C compression name exceeds COMM");
                if(tag(b.subspan(18),"sowt")) {
                    if(info.depth!=16)return fail(ImportError::Unsupported,"AIFF-C sowt requires 16-bit little-endian PCM");
                    info.littleEndian=true;
                } else if(tag(b.subspan(18),"fl32") || tag(b.subspan(18),"FL32"))info.encoding=Encoding::FloatPcm;
                else if(!tag(b.subspan(18),"NONE") && !tag(b.subspan(18),"twos"))return fail(ImportError::Unsupported,"Unsupported AIFF-C compression");
            }
            if(info.encoding==Encoding::FloatPcm ? info.depth!=32 : (info.depth!=8 && info.depth!=16 && info.depth!=24))
                return fail(ImportError::Unsupported,"Unsupported AIFF PCM depth");
            align=info.channels*(info.depth/8);
        } else if(!wave && tag(name,"FVER")) {
            if(version || bytes!=4 || number(b.first(4),false)!=0xa2805140)return fail(ImportError::Malformed,"Unsupported AIFF-C format version");
            version=true;
        } else if(!wave && tag(name,"SSND")) {
            if(data || bytes<8)return fail(ImportError::Malformed,"Incomplete or duplicate AIFF SSND chunk");
            data=true;auto offset=number(b.first(4),false);blockSize=number(b.subspan(4,4),false);
            if(offset>bytes-8)return fail(ImportError::Malformed,"AIFF sound offset exceeds SSND");
            info.dataOffset=payload+8+offset;info.dataBytes=bytes-8-offset;
        }
        at=payload+bytes;
        if(at<end && (bytes&1))++at;
    }
    if(!format || !data || !align || (aifc && !version))return fail(ImportError::Malformed,"Required audio format/data chunks are missing");
    if(wave) {
        if(info.dataBytes%align)return fail(ImportError::Truncated,"WAVE data ends in a partial sample frame");
        info.frames=info.dataBytes/align;
        if(fact && factFrames!=info.frames)return fail(ImportError::Malformed,"WAVE fact count disagrees with data");
    } else {
        info.frames=declaredFrames;const auto required=info.frames*align;
        if(info.dataBytes<required)return fail(ImportError::Truncated,"AIFF sound data is shorter than COMM declares");
        if(info.dataBytes!=required && (!blockSize || info.dataBytes-required>=blockSize))
            return fail(ImportError::Malformed,"AIFF sound length disagrees with COMM");
        info.dataBytes=required;
    }
    return limits(info);
}
ProbeResult flac(const ByteSource& source) {
    CodecInfo info;info.container=Container::Flac;info.encoding=Encoding::Flac;
    std::uint64_t at=4;bool first=true,last=false;
    std::array<std::byte,34> buffer{};
    while(!last) {
        if(!source.read(at,std::span(buffer.data(),4)))return fail(ImportError::Truncated,"Incomplete FLAC metadata header");
        unsigned type=std::to_integer<unsigned>(buffer[0]);last=type&128;type&=127;
        auto bytes=number(Bytes(buffer.data()+1,3),false);at+=4;
        if(bytes>source.size-at)return fail(ImportError::Truncated,"FLAC metadata exceeds the source");
        if((first && type!=0) || (!first && type==0) || type==127)return fail(ImportError::Malformed,"Invalid FLAC STREAMINFO order or metadata type");
        if(first) {
            if(bytes!=34 || !source.read(at,buffer))return fail(ImportError::Malformed,"Invalid FLAC STREAMINFO length");
            Bytes b(buffer);auto minimum=number(b.first(2),false),maximum=number(b.subspan(2,2),false);
            if(minimum<16 || maximum<minimum)return fail(ImportError::Malformed,"Invalid FLAC block size");
            auto packed=number(b.subspan(10,8),false);info.rate=packed>>44;info.channels=((packed>>41)&7)+1;
            info.depth=info.containerDepth=((packed>>36)&31)+1;info.frames=packed&0xfffffffffull;
            if(info.depth!=8 && info.depth!=16 && info.depth!=24)return fail(ImportError::Unsupported,"FLAC requires 8/16/24-bit source PCM");
            for(unsigned i=0;i<16;++i)info.md5[i]=std::to_integer<std::uint8_t>(b[18+i]);
        }
        first=false;at+=bytes;
    }
    if(at==source.size)return fail(ImportError::Truncated,"FLAC contains no audio frames");
    info.dataOffset=at;info.dataBytes=source.size-at;return limits(info,true);
}
}
ProbeResult probe(const ByteSource& source) {
    if(source.size>2147483648ull)return fail(ImportError::SourceLimit,"Source file exceeds 2 GiB");
    if(source.cancelled())return fail(ImportError::Cancelled,"Audio probing cancelled");
    std::array<std::byte,12> header{};
    if(source.size<4 || !source.read(0,std::span(header.data(),std::min<std::uint64_t>(header.size(),source.size))))
        return fail(ImportError::Truncated,"Audio header is incomplete or unreadable");
    if(tag(header,"RIFF")){auto result=pcm(source,true);if(result.status || result.status.error!=ImportError::Unsupported)return result;return probeCompressed(source);}
    if(tag(header,"FORM"))return pcm(source,false);
    if(tag(header,"fLaC"))return flac(source);
    if(tag(header,"OggS"))return probeVorbis(source);
    return probeCompressed(source);
}
DecodeResult decodeAudio(const ByteSource& source) {
    CodecMemoryScope memory;
    try {
        auto parsed=probe(source);if(!parsed.status)return {parsed.status,{}};
        switch(parsed.info->encoding) {
            case Encoding::IntegerPcm:case Encoding::FloatPcm:return decodePcm(source,*parsed.info);
            case Encoding::Flac:return decodeFlac(source,*parsed.info);
            case Encoding::Vorbis:return decodeVorbis(source,*parsed.info);
            case Encoding::Mp3:case Encoding::Aac:case Encoding::Alac:return decodeCompressed(source,*parsed.info);
            default:return {{ImportError::Unsupported,"Decoder route is not available"},{}};
        }
    } catch(const std::bad_alloc&) {memory.releaseFailedAllocations();return {{ImportError::Allocation,"Not enough memory to decode this source"},{}};}
      catch(...) {memory.releaseFailedAllocations();return {{ImportError::Decode,"Audio decoding failed"},{}};}
}
}
