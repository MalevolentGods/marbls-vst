// SPDX-License-Identifier: AGPL-3.0-only
#include "CompressedProbe.h"
#import <AVFoundation/AVFoundation.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <thread>
namespace marbls::sample {
using namespace compressed;
namespace {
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
ProbeResult probeAppleContainer(const ByteSource& source){
    Buffer b{};
    if(!read(source,0,b.data(),std::min<std::uint64_t>(12,source.size)))return fail(ImportError::IO,"Unreadable header");
    CodecInfo info;info.dataBytes=source.size;
    if(!std::memcmp(b.data()+4,"ftyp",4) || !std::memcmp(b.data()+4,"moov",4) || !std::memcmp(b.data()+4,"free",4)){
        Movie movie;walk(source,0,source.size,0,movie);
        if(movie.bad)return fail(source.cancelled()?ImportError::Cancelled:ImportError::Malformed,"Invalid MP4 atoms or external media references");
        if(movie.audioTracks!=1 || movie.protectedAudio || !movie.allowed)return fail(ImportError::Unsupported,"Choose one unprotected AAC or ALAC audio track");
        if(auto status=avPreflight(source);!status)return {status,{}};
        info.container=Container::Mp4;return describeApple(source,info);
    }
    if(b[0]==255 && (b[1]&0xf6)==0xf0)return adts(source);
    return fail(ImportError::Unsupported,"This compressed audio container is not supported");
}
}
