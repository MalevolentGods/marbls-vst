// SPDX-License-Identifier: AGPL-3.0-only
#include "Codecs.h"
#include "state/MediaIdentity.h"
#import <AudioToolbox/AudioToolbox.h>
#include <algorithm>
#include <bit>
#include <cmath>
namespace marbls::sample {
namespace {
struct Input {
    const ByteSource& source;std::uint64_t begin{},length{};bool failed{};
    AudioFileID file{};AudioConverterRef converter{};
    AudioStreamBasicDescription format{};
    std::uint64_t packet{},packets{};
    std::array<std::byte,65536> bytes{};
    std::array<AudioStreamPacketDescription,64> descriptions{};
    ~Input(){if(converter)AudioConverterDispose(converter);if(file)AudioFileClose(file);}
};
OSStatus read(void* context,SInt64 position,UInt32 requested,void* data,UInt32* actual){
    auto& input=*static_cast<Input*>(context);*actual=0;
    if(position<0 || std::uint64_t(position)>input.length){input.failed=true;return kAudioFilePositionError;}
    auto count=static_cast<UInt32>(std::min<std::uint64_t>(requested,input.length-position));
    while(*actual<count){auto size=std::min<UInt32>(65536,count-*actual);
        if(!input.source.read(input.begin+position+*actual,{static_cast<std::byte*>(data)+*actual,size})){
            input.failed=true;return kAudioFileUnspecifiedError;
        }*actual+=size;
    }
    return noErr;
}
SInt64 size(void* context){return static_cast<Input*>(context)->length;}
template<class T> bool property(AudioFileID file,AudioFilePropertyID id,T& value){UInt32 size=sizeof(T);return AudioFileGetProperty(file,id,&size,&value)==noErr && size==sizeof(T);}
ImportStatus open(Input& input,const CodecInfo& info){
    auto hint=info.container==Container::Adts?kAudioFileAAC_ADTSType:info.container==Container::Mp4?kAudioFileM4AType:kAudioFileMP3Type;
    if(AudioFileOpenWithCallbacks(&input,read,nullptr,size,nullptr,hint,&input.file)!=noErr || input.failed)
        return {ImportError::Decode,"AudioToolbox could not open this compressed stream"};
    if(!property(input.file,kAudioFilePropertyDataFormat,input.format)||!property(input.file,kAudioFilePropertyAudioDataPacketCount,input.packets))
        return {ImportError::Decode,"AudioToolbox did not provide stream attributes and packet count"};
    auto& f=input.format;
    if(!std::isfinite(f.mSampleRate)||f.mSampleRate<1||f.mSampleRate>192000||std::floor(f.mSampleRate)!=f.mSampleRate||f.mChannelsPerFrame<1||f.mChannelsPerFrame>2)
        return {ImportError::Unsupported,"Compressed audio must have one or two channels at a supported integer source rate"};
    if((info.rate && info.rate!=f.mSampleRate)||(info.channels && info.channels!=f.mChannelsPerFrame))
        return {ImportError::Decode,"System decoder attributes disagree with validated framing"};
    if((info.container==Container::Mp4 && f.mFormatID!=kAudioFormatMPEG4AAC && f.mFormatID!=kAudioFormatAppleLossless)||
       (info.container==Container::Adts && f.mFormatID!=kAudioFormatMPEG4AAC)||
       ((info.container==Container::Mpeg || info.container==Container::Wave) && f.mFormatID!=kAudioFormatMPEGLayer3))
        return {ImportError::Unsupported,"System decoder reported an excluded audio codec"};
    if(!input.packets || !f.mFramesPerPacket || input.packets>std::uint64_t(f.mSampleRate)*300/f.mFramesPerPacket+2)
        return {ImportError::DurationLimit,"Compressed stream has an invalid or excessive packet count"};
    return {};
}
OSStatus packets(AudioConverterRef,UInt32* count,AudioBufferList* buffers,AudioStreamPacketDescription** descriptions,void* context){
    auto& input=*static_cast<Input*>(context);
    *count=std::min<UInt32>(*count,input.descriptions.size());
    UInt32 bytes=input.bytes.size();auto error=AudioFileReadPacketData(input.file,false,&bytes,input.descriptions.data(),input.packet,count,input.bytes.data());
    if(error==kAudioFileEndOfFileError)error=noErr;
    if(error || input.failed || input.source.cancelled()){input.failed=true;*count=0;return error?error:kAudioFileUnspecifiedError;}
    if(*count>input.packets-input.packet){input.failed=true;*count=0;return kAudioFileInvalidPacketOffsetError;}
    input.packet+=*count;buffers->mNumberBuffers=1;
    buffers->mBuffers[0]={input.format.mChannelsPerFrame,bytes,input.bytes.data()};
    if(descriptions)*descriptions=input.descriptions.data();return noErr;
}
}
ProbeResult describeApple(const ByteSource& source,CodecInfo info){
    Input input{source,info.container==Container::Wave?info.dataOffset:0,info.container==Container::Wave?info.dataBytes:source.size};
    if(auto status=open(input,info);!status)return {status,{}};
    const auto& f=input.format;info.rate=f.mSampleRate;info.channels=f.mChannelsPerFrame;
    if(info.container==Container::Mp4){
        info.encoding=f.mFormatID==kAudioFormatAppleLossless?Encoding::Alac:Encoding::Aac;
        AudioFilePacketTableInfo table{};
        if(property(input.file,kAudioFilePropertyPacketTableInfo,table)){
            if(table.mNumberValidFrames<1 || table.mPrimingFrames<0 || table.mRemainderFrames<0)return {{ImportError::Malformed,"Invalid MP4 packet-table range"},{}};
            info.frames=table.mNumberValidFrames;info.priming=table.mPrimingFrames;info.remainder=table.mRemainderFrames;info.hasGapless=true;
        }else{
            info.frames=input.packets*f.mFramesPerPacket;
        }
        info.rawFrames=input.packets*f.mFramesPerPacket;
        if(info.encoding==Encoding::Alac){
            SInt32 depth=0;property(input.file,kAudioFilePropertySourceBitDepth,depth);
            if(depth!=16 && depth!=20 && depth!=24 && depth!=32)return {{ImportError::Unsupported,"ALAC source depth must be 16, 20, 24 or 32 bits"},{}};
            info.depth=info.containerDepth=depth;
        }
    }else if(info.rawFrames!=input.packets*f.mFramesPerPacket)
        return {{ImportError::Decode,"System packet count disagrees with validated compressed frames"},{}};
    if(!info.frames || info.frames>std::uint64_t(info.rate)*300)return {{ImportError::DurationLimit,"Playable compressed audio exceeds 300 seconds or is empty"},{}};
    if(info.frames>512ull*1024*1024/(4*info.channels))return {{ImportError::MemoryLimit,"Playable compressed audio exceeds 512 MiB"},{}};
    return {{},info};
}
DecodeResult decodeCompressed(const ByteSource& source,const CodecInfo& info){
    Input input{source,info.container==Container::Wave?info.dataOffset:0,info.container==Container::Wave?info.dataBytes:source.size};
    if(auto status=open(input,info);!status)return {status,{}};
    const bool integer=info.encoding==Encoding::Alac;
    AudioStreamBasicDescription client{double(info.rate),kAudioFormatLinearPCM,
        kAudioFormatFlagIsPacked|(integer?kAudioFormatFlagIsSignedInteger:kAudioFormatFlagIsFloat),4*info.channels,1,4*info.channels,info.channels,32,0};
    if(AudioConverterNew(&input.format,&client,&input.converter)!=noErr)return {{ImportError::Decode,"Could not create source-rate AudioToolbox decoder"},{}};
    UInt32 cookieSize=0;
    if(AudioFileGetPropertyInfo(input.file,kAudioFilePropertyMagicCookieData,&cookieSize,nullptr)==noErr && cookieSize){
        if(cookieSize>input.bytes.size())return {{ImportError::MemoryLimit,"Compressed decoder cookie exceeds the bounded scratch buffer"},{}};
        if(AudioFileGetProperty(input.file,kAudioFilePropertyMagicCookieData,&cookieSize,input.bytes.data())!=noErr ||
           AudioConverterSetProperty(input.converter,kAudioConverterDecompressionMagicCookie,cookieSize,input.bytes.data())!=noErr)
            return {{ImportError::Decode,"Compressed decoder cookie is invalid"},{}};
    }
    DecodedAudio audio;audio.rate=info.rate;audio.channels=audio.sourceChannels=info.channels;audio.depth=info.depth;
    audio.frames=info.frames;audio.priming=info.priming;audio.validStart=info.priming;audio.validEnd=info.priming+info.frames;
    audio.decoder=integer?"AudioToolbox native-rate integer ALAC":info.encoding==Encoding::Mp3?
        "AudioToolbox MP3; intrinsic decoder delay 529; full untagged tail retained":"AudioToolbox native-rate float AAC";
    if(integer)audio.pcm=IntegerPlanes{};else audio.pcm=FloatPlanes{};
    std::visit([&](auto& planes){for(unsigned c=0;c<info.channels;++c)planes[c].resize(info.frames);},audio.pcm);
    std::array<std::uint32_t,8192> output{};std::uint64_t raw=0,retained=0;
    for(;;){
        if(source.cancelled())return {{ImportError::Cancelled,"Compressed audio decoding cancelled"},{}};
        UInt32 count=4096;AudioBufferList list{1,{{info.channels,static_cast<UInt32>(output.size()*4),output.data()}}};
        auto error=AudioConverterFillComplexBuffer(input.converter,packets,&input,&count,&list,nullptr);
        if(error || input.failed)return {{ImportError::Decode,"AudioToolbox reported a compressed audio decode/read error"},{}};
        if(!count)break;
        if(count>4096 || raw>info.rawFrames || count>info.rawFrames-raw)return {{ImportError::Decode,"Decoded audio exceeds the validated packet count"},{}};
        auto first=std::max(raw,audio.validStart),last=std::min(raw+count,audio.validEnd);
        for(auto frame=first;frame<last;++frame)for(unsigned channel=0;channel<info.channels;++channel){
            auto value=output[(frame-raw)*info.channels+channel];auto destination=frame-audio.validStart;
            if(integer)std::get<IntegerPlanes>(audio.pcm)[channel][destination]=std::bit_cast<std::int32_t>(value);
            else std::get<FloatPlanes>(audio.pcm)[channel][destination]=std::bit_cast<float>(value);
        }
        if(last>first)retained+=last-first;raw+=count;
    }
    if(input.packet!=input.packets || retained!=info.frames || raw<audio.validEnd ||
       (!integer && raw!=info.rawFrames))return {{ImportError::Decode,"Compressed decode ended before the complete validated audio range"},{}};
    audio.rawFrames=raw;audio.remainder=raw-audio.validEnd;
    if(auto status=state::sanitizePcm(audio,&source);!status)return {status,{}};
    return {{},std::move(audio)};
}
}
