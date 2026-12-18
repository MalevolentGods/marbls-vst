// SPDX-License-Identifier: AGPL-3.0-only
#include "Codecs.h"
#import <AVFoundation/AVFoundation.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <thread>
namespace marbls::sample {
namespace {
using Buffer=std::array<unsigned char,2048>;
std::uint64_t be(const unsigned char* b,unsigned n){std::uint64_t x=0;while(n--)x=(x<<8)|*b++;return x;}
std::uint64_t le(const unsigned char* b,unsigned n){std::uint64_t x=0;for(unsigned i=0;i<n;++i)x|=std::uint64_t(b[i])<<(8*i);return x;}
bool read(const ByteSource& s,std::uint64_t at,void* b,std::size_t n){return s.read(at,{static_cast<std::byte*>(b),n});}
ProbeResult fail(ImportError e,const char* m){return {{e,m},{}};}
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
                xing=true;auto flags=be(b.data()+offset+4,4);offset+=8;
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
    return describeApple(source,info);
}
ProbeResult adts(const ByteSource& source){
    CodecInfo info;info.container=Container::Adts;info.encoding=Encoding::Aac;info.dataBytes=source.size;
    constexpr unsigned rates[]{96000,88200,64000,48000,44100,32000,24000,22050,16000,12000,11025,8000,7350};
    std::uint64_t at=0;unsigned profile=0;
    while(at<source.size){
        unsigned char b[9]{};if(source.size-at<7 || !read(source,at,b,7))return fail(ImportError::Truncated,"Incomplete ADTS header");
        unsigned index=(b[2]>>2)&15,ch=((b[2]&1)<<2)|(b[3]>>6),p=b[2]>>6;
        unsigned length=((b[3]&3)<<11)|(b[4]<<3)|(b[5]>>5),header=(b[1]&1)?7:9;
        if(b[0]!=255 || (b[1]&0xf6)!=0xf0 || index>=13 || ch<1 || ch>2 || p!=1)
            return fail(ImportError::Malformed,"Unsupported or malformed unprotected mono/stereo ADTS AAC-LC header");
        if(length<header || length>source.size-at)return fail(ImportError::Truncated,"Incomplete ADTS audio frame");
        if(at && (info.rate!=rates[index] || info.channels!=ch || profile!=p))return fail(ImportError::Unsupported,"ADTS stream changes format");
        info.rate=rates[index];info.channels=ch;profile=p;info.frames+=1024*(1+(b[6]&3));at+=length;
    }
    info.rawFrames=info.frames;return describeApple(source,info);
}
struct Atom {std::uint64_t body{},end{};std::array<unsigned char,4> type{};};
bool atom(const ByteSource& s,std::uint64_t at,std::uint64_t end,Atom& a){
    unsigned char h[16]{};if(end-at<8 || !read(s,at,h,8))return false;
    auto size=be(h,4);unsigned header=8;if(size==1){if(end-at<16 || !read(s,at+8,h+8,8))return false;size=be(h+8,8);header=16;}
    if(!size)size=end-at;if(size<header || size>end-at)return false;
    a.body=at+header;a.end=at+size;std::copy_n(h+4,4,a.type.begin());return true;
}
bool tag(const Atom& a,const char* t){return !std::memcmp(a.type.data(),t,4);}
struct Movie {unsigned audioTracks{};bool bad{},protectedAudio{},allowed{};};
// Walk only structural atoms. mdat, free, video payload and metadata are skipped.
void walk(const ByteSource& s,std::uint64_t begin,std::uint64_t end,unsigned level,Movie& movie,bool* audio=nullptr){
    if(level>8){movie.bad=true;return;}
    for(auto at=begin;at<end;){
        Atom a;if(!atom(s,at,end,a)){movie.bad=true;return;}at=a.end;
        if(tag(a,"trak")){bool isAudio=false;walk(s,a.body,a.end,level+1,movie,&isAudio);if(isAudio)++movie.audioTracks;}
        else if(tag(a,"moov")||tag(a,"mdia")||tag(a,"minf")||tag(a,"stbl")||tag(a,"dinf"))walk(s,a.body,a.end,level+1,movie,audio);
        else if(tag(a,"hdlr")){unsigned char h[12]{};if(a.end-a.body<12 || !read(s,a.body,h,12)){movie.bad=true;return;}if(audio && !std::memcmp(h+8,"soun",4))*audio=true;}
        else if(tag(a,"dref")){
            unsigned char h[8]{};if(a.end-a.body<8 || !read(s,a.body,h,8)){movie.bad=true;return;}
            auto count=be(h+4,4),pos=a.body+8;
            while(count--){Atom ref;unsigned char flags[4]{};if(!atom(s,pos,a.end,ref)||ref.end-ref.body<4||!read(s,ref.body,flags,4)||!(be(flags,4)&1)){movie.bad=true;return;}pos=ref.end;}
            if(pos!=a.end)movie.bad=true;
        }else if(tag(a,"stsd")){
            unsigned char h[8]{};if(a.end-a.body<8||!read(s,a.body,h,8)){movie.bad=true;return;}
            auto count=be(h+4,4),pos=a.body+8;
            while(count--){Atom desc;if(!atom(s,pos,a.end,desc)){movie.bad=true;return;}pos=desc.end;
                if(tag(desc,"enca")||tag(desc,"encv"))movie.protectedAudio=true;
                if(tag(desc,"mp4a")||tag(desc,"alac"))movie.allowed=true;
            }
            if(pos!=a.end)movie.bad=true;
        }
        if(movie.bad || s.cancelled()){movie.bad=true;return;}
    }
}
ImportStatus avPreflight(const ByteSource& source){
    if(!source.localPath)return {ImportError::IO,"MP4 preflight requires a stable local source pathname"};
    @autoreleasepool {
        NSString* path=[NSString stringWithUTF8String:source.localPath];if(!path)return {ImportError::IO,"Source pathname is not valid UTF-8"};
        AVURLAsset* asset=[AVURLAsset URLAssetWithURL:[NSURL fileURLWithPath:path] options:@{AVURLAssetPreferPreciseDurationAndTimingKey:@YES}];
        struct Result {std::atomic<bool> done{false};bool valid{};};auto result=std::make_shared<Result>();
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        [asset loadValuesAsynchronouslyForKeys:@[@"tracks",@"hasProtectedContent"] completionHandler:^{
            @autoreleasepool {
                NSError* error=nil;
                if([asset statusOfValueForKey:@"tracks" error:&error]==AVKeyValueStatusLoaded &&
                   [asset statusOfValueForKey:@"hasProtectedContent" error:&error]==AVKeyValueStatusLoaded && !asset.hasProtectedContent){
                    unsigned tracks=0;for(AVAssetTrack* track in asset.tracks)if([track.mediaType isEqualToString:AVMediaTypeAudio])++tracks;
                    result->valid=tracks==1;
                }
                result->done.store(true,std::memory_order_release);
            }
        }];
#pragma clang diagnostic pop
        auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while(!result->done.load(std::memory_order_acquire)){
            if(source.cancelled()){[asset cancelLoading];return {ImportError::Cancelled,"MP4 preflight cancelled"};}
            if(std::chrono::steady_clock::now()>=deadline){[asset cancelLoading];return {ImportError::IO,"MP4 metadata preflight timed out"};}
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if(!result->valid)return {ImportError::Unsupported,"Choose an unprotected MP4 with exactly one audio track"};
        return {};
    }
}
}
ProbeResult probeApple(const ByteSource& source){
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
    if(!std::memcmp(b.data()+4,"ftyp",4) || !std::memcmp(b.data()+4,"moov",4) || !std::memcmp(b.data()+4,"free",4)){
        Movie movie;walk(source,0,source.size,0,movie);
        if(movie.bad)return fail(source.cancelled()?ImportError::Cancelled:ImportError::Malformed,"Invalid MP4 atoms or external media references");
        if(movie.audioTracks!=1 || movie.protectedAudio || !movie.allowed)return fail(ImportError::Unsupported,"Choose one unprotected AAC or ALAC audio track");
        if(auto status=avPreflight(source);!status)return {status,{}};
        info.container=Container::Mp4;return describeApple(source,info);
    }
    if(b[0]==255 && (b[1]&0xf6)==0xf0)return adts(source);
    if(!std::memcmp(b.data(),"ID3",3) || (b[0]==255 && (b[1]&0xe0)==0xe0)){info.container=Container::Mpeg;return mpeg(source,info);}
    return fail(ImportError::Unsupported,"This compressed audio container is not supported");
}
}
