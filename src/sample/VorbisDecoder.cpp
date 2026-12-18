// SPDX-License-Identifier: AGPL-3.0-only
#include "Codecs.h"
#include "CodecMemory.h"
#include "state/MediaIdentity.h"
#include <ogg/ogg.h>
#define OV_EXCLUDE_STATIC_CALLBACKS
#include <vorbis/vorbisfile.h>
#include <algorithm>
#include <cstring>
#include <limits>
namespace marbls::sample {
namespace {
std::uint64_t little(const unsigned char* p,unsigned bytes) {
    std::uint64_t n=0;for(unsigned i=0;i<bytes;++i)n|=std::uint64_t(p[i])<<(8*i);return n;
}
ProbeResult fail(ImportError error,const char* message) {return {{error,message},{}};}
struct Input {
    const ByteSource& source;std::uint64_t begin{},length{},position{};bool failed{};
};
std::size_t read(void* destination,std::size_t size,std::size_t count,void* context) {
    auto& input=*static_cast<Input*>(context);
    if(!size || !count)return 0;
    if(size>65536 || count>std::numeric_limits<std::size_t>::max()/size) {input.failed=true;return 0;}
    auto bytes=std::min<std::uint64_t>({size*count,input.length-input.position,65536});
    bytes-=bytes%size;
    if(!bytes)return 0;
    if(!input.source.read(input.begin+input.position,std::span(static_cast<std::byte*>(destination),static_cast<std::size_t>(bytes)))) {
        input.failed=true;return 0;
    }
    input.position+=bytes;return bytes/size;
}
struct Decoder {
    OggVorbis_File file{};bool opened{};
    ~Decoder(){if(opened && !codecAllocationFailed())ov_clear(&file);}
};
}
ProbeResult probeVorbis(const ByteSource& source) {
    if(source.size>2147483648ull)return fail(ImportError::SourceLimit,"Source file exceeds 2 GiB");
    std::array<unsigned char,65536> page{};
    CodecInfo info;info.container=Container::Ogg;info.encoding=Encoding::Vorbis;
    std::uint64_t offset=0,priorGranule=0;std::uint32_t serial=0,sequence=0;
    bool active=false,continuation=false,haveFormat=false;
    while(offset<source.size) {
        if(source.cancelled())return fail(ImportError::Cancelled,"Vorbis probing cancelled");
        if(source.size-offset<27 || !source.read(offset,std::span(reinterpret_cast<std::byte*>(page.data()),27)))
            return fail(ImportError::Truncated,"Incomplete Ogg page header");
        if(std::memcmp(page.data(),"OggS",4)!=0 || page[4]!=0 || (page[5]&~7u))
            return fail(ImportError::Malformed,"Invalid Ogg page capture, version or flags");
        unsigned segments=page[26],header=27+segments;
        if(!source.read(offset+27,std::span(reinterpret_cast<std::byte*>(page.data()+27),segments)))
            return fail(ImportError::Truncated,"Incomplete Ogg lacing table");
        unsigned payload=0;for(unsigned i=0;i<segments;++i)payload+=page[27+i];
        auto bytes=header+payload;
        if(bytes>source.size-offset || !source.read(offset+header,std::span(reinterpret_cast<std::byte*>(page.data()+header),payload)))
            return fail(ImportError::Truncated,"Incomplete Ogg page payload");
        const auto checksum=little(page.data()+22,4);
        ogg_page og{page.data(),static_cast<long>(header),page.data()+header,static_cast<long>(payload)};
        ogg_page_checksum_set(&og);
        if(little(page.data()+22,4)!=checksum)return fail(ImportError::Decode,"Ogg page CRC does not match");
        auto pageSerial=static_cast<std::uint32_t>(little(page.data()+14,4));
        auto pageSequence=static_cast<std::uint32_t>(little(page.data()+18,4));
        auto granule=little(page.data()+6,8);auto flags=page[5];
        if(!active) {
            if(!(flags&2) || (flags&1) || pageSequence!=0 || segments!=1 || payload!=30)
                return fail(ImportError::Unsupported,"Ogg must contain a sequential Vorbis audio stream");
            auto* id=page.data()+header;
            if(id[0]!=1 || std::memcmp(id+1,"vorbis",6)!=0)
                return fail(ImportError::Unsupported,"Only Ogg Vorbis is supported; Ogg FLAC and Opus are excluded");
            auto rate=static_cast<std::uint32_t>(little(id+12,4));unsigned channels=id[11];
            unsigned small=id[28]&15u,large=id[28]>>4;
            if(little(id+7,4)!=0 || !rate || rate>192000 || channels<1 || channels>2 ||
               small<6 || large>13 || small>large || !(id[29]&1))
                return fail(ImportError::Unsupported,"Unsupported Vorbis version, channels, rate or block sizes");
            if(haveFormat && (rate!=info.rate || channels!=info.channels))
                return fail(ImportError::Unsupported,"Chained Vorbis streams must retain sample rate and channels");
            info.rate=rate;info.channels=channels;haveFormat=true;active=true;continuation=false;
            serial=pageSerial;sequence=0;priorGranule=0;
        } else if((flags&2) || pageSerial!=serial || pageSequence!=sequence+1 || bool(flags&1)!=continuation)
            return fail(ImportError::Decode,"Ogg stream/page sequence or packet continuation is invalid");
        sequence=pageSequence;continuation=segments && page[header-1]==255;
        if(granule!=std::numeric_limits<std::uint64_t>::max()) {
            if(granule<priorGranule || granule>std::uint64_t(info.rate)*300)
                return fail(ImportError::Decode,"Ogg page granule is invalid");
            priorGranule=granule;
        }
        if(flags&4) {
            if(continuation || granule==std::numeric_limits<std::uint64_t>::max())
                return fail(ImportError::Decode,"Ogg stream has an incomplete final packet or granule");
            if(info.frames>std::uint64_t(info.rate)*300-granule)
                return fail(ImportError::DurationLimit,"Chained Vorbis audio exceeds 300 seconds");
            info.frames+=granule;active=false;
        }
        offset+=bytes;
    }
    if(active || !haveFormat || !info.frames)return fail(ImportError::Truncated,"Vorbis has no complete playable final stream");
    if(info.frames>512ull*1024*1024/(4*info.channels))return fail(ImportError::MemoryLimit,"Vorbis playable audio exceeds 512 MiB");
    info.dataBytes=source.size;return {{},info};
}
DecodeResult decodeVorbis(const ByteSource& source,const CodecInfo& info) {
    if(info.container!=Container::Ogg || info.encoding!=Encoding::Vorbis || !info.rate || info.rate>192000 ||
       !info.frames || info.frames>std::uint64_t(info.rate)*300 || !info.channels || info.channels>2)
        return {{ImportError::Malformed,"Invalid prepared Vorbis description"},{}};
    DecodedAudio audio;audio.rate=info.rate;audio.channels=audio.sourceChannels=info.channels;
    audio.frames=audio.rawFrames=audio.validEnd=info.frames;audio.decoder="libvorbis 1.3.7 strict Ogg streaming";
    audio.pcm=FloatPlanes{};auto& planes=std::get<FloatPlanes>(audio.pcm);
    for(unsigned channel=0;channel<info.channels;++channel)planes[channel].resize(info.frames);
    std::uint64_t frames=0,begin=0;
    while(begin<source.size) {
      // Locate one already preflighted link without retaining an unbounded chain index.
      std::uint64_t end=begin,linkFrames=0;
      for(;;) {
        std::array<unsigned char,282> header{};
        if(!source.read(end,std::span(reinterpret_cast<std::byte*>(header.data()),27)) ||
           !source.read(end+27,std::span(reinterpret_cast<std::byte*>(header.data()+27),header[26])))
            return {{ImportError::Truncated,"Ogg link changed after preflight"},{}};
        std::uint64_t size=27+header[26];for(unsigned i=0;i<header[26];++i)size+=header[27+i];
        if(size>source.size-end)return {{ImportError::Truncated,"Ogg link exceeds source extent"},{}};
        end+=size;
        if(header[5]&4) {linkFrames=little(header.data()+6,8);break;}
      }
      Input input{source,begin,end-begin};Decoder decoder;
      ov_callbacks callbacks{read,nullptr,nullptr,nullptr};
      if(ov_open_callbacks(&input,&decoder.file,nullptr,0,callbacks)<0)
          return {{source.cancelled()?ImportError::Cancelled:ImportError::Decode,"Vorbis headers could not be decoded"},{}};
      decoder.opened=true;
      std::uint64_t linkDecoded=0;
      for(;;) {
        if(source.cancelled())return {{ImportError::Cancelled,"Vorbis decoding cancelled"},{}};
        float** values=nullptr;int section=0;auto count=ov_read_float(&decoder.file,&values,4096,&section);
        if(count<0 || input.failed)return {{ImportError::Decode,"Vorbis packet hole or decode/read error"},{}};
        if(!count)break;
        const auto* format=ov_info(&decoder.file,-1);
        if(!format || format->rate!=info.rate || format->channels!=info.channels ||
           frames>info.frames || static_cast<std::uint64_t>(count)>info.frames-frames)
            return {{ImportError::Decode,"Vorbis decoded attributes or length disagree with page granules"},{}};
        for(unsigned channel=0;channel<info.channels;++channel)
            std::copy_n(values[channel],count,planes[channel].data()+frames);
        frames+=count;linkDecoded+=count;
      }
      if(linkDecoded!=linkFrames || input.position!=input.length)
          return {{ImportError::Decode,"Vorbis link did not decode through its final granule"},{}};
      begin=end;
    }
    if(frames!=info.frames)
        return {{ImportError::Decode,"Vorbis did not decode exactly through its final granule"},{}};
    if(auto status=state::sanitizePcm(audio,&source);!status)return {status,{}};
    return {{},std::move(audio)};
}
}
