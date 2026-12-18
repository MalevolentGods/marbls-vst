// SPDX-License-Identifier: AGPL-3.0-only
#include "Codecs.h"
#include "CodecMemory.h"
#include <juce_audio_formats/codecs/flac/stream_decoder.h>
#include <algorithm>
#include <bit>
#include <memory>
namespace marbls::sample {
namespace {
struct DecodeContext {
    const ByteSource& source;
    const CodecInfo& info;
    IntegerPlanes* planes{};
    std::uint64_t reserved{},position{},frames{},blocks{};
    bool metadata{},failed{};
    ImportStatus status{};
    void reject(ImportError error,const char* message) noexcept {failed=true;status={error,message};}
};
FLAC__StreamDecoderReadStatus read(const FLAC__StreamDecoder*,FLAC__byte buffer[],size_t* bytes,void* client) {
    auto& c=*static_cast<DecodeContext*>(client);
    if(c.source.cancelled()) {c.reject(ImportError::Cancelled,"FLAC decoding cancelled");return FLAC__STREAM_DECODER_READ_STATUS_ABORT;}
    if(!*bytes)return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
    auto n=std::min<std::uint64_t>({*bytes,c.source.size-c.position,65536});
    *bytes=static_cast<std::size_t>(n);
    if(!n)return FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM;
    if(!c.source.read(c.position,std::span(reinterpret_cast<std::byte*>(buffer),static_cast<std::size_t>(n)))) {
        c.reject(ImportError::IO,"FLAC source could not be read completely");return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
    }
    c.position+=n;return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
}
FLAC__StreamDecoderTellStatus tell(const FLAC__StreamDecoder*,FLAC__uint64* offset,void* client) {
    *offset=static_cast<DecodeContext*>(client)->position;return FLAC__STREAM_DECODER_TELL_STATUS_OK;
}
FLAC__StreamDecoderLengthStatus length(const FLAC__StreamDecoder*,FLAC__uint64* bytes,void* client) {
    *bytes=static_cast<DecodeContext*>(client)->source.size;return FLAC__STREAM_DECODER_LENGTH_STATUS_OK;
}
FLAC__bool eof(const FLAC__StreamDecoder*,void* client) {
    auto& c=*static_cast<DecodeContext*>(client);return c.position==c.source.size;
}
void metadata(const FLAC__StreamDecoder*,const FLAC__StreamMetadata* metadata,void* client) {
    auto& c=*static_cast<DecodeContext*>(client);
    if(metadata->type!=FLAC__METADATA_TYPE_STREAMINFO)return;
    const auto& stream=metadata->data.stream_info;
    if(c.metadata || stream.sample_rate!=c.info.rate || stream.channels!=c.info.channels ||
       stream.bits_per_sample!=c.info.depth || stream.total_samples!=c.info.frames)
        c.reject(ImportError::Decode,"FLAC metadata disagrees with the validated source");
    c.metadata=true;
}
FLAC__StreamDecoderWriteStatus write(const FLAC__StreamDecoder*,const FLAC__Frame* frame,
                                     const FLAC__int32* const samples[],void* client) {
    auto& c=*static_cast<DecodeContext*>(client);const auto& h=frame->header;
    if(c.source.cancelled())c.reject(ImportError::Cancelled,"FLAC decoding cancelled");
    if(!c.metadata || h.channels!=c.info.channels || h.sample_rate!=c.info.rate || h.bits_per_sample!=c.info.depth || !h.blocksize)
        c.reject(ImportError::Decode,"FLAC frame attributes changed or are invalid");
    if((h.number_type==FLAC__FRAME_NUMBER_TYPE_SAMPLE_NUMBER && h.number.sample_number!=c.frames) ||
       (h.number_type==FLAC__FRAME_NUMBER_TYPE_FRAME_NUMBER && h.number.frame_number!=c.blocks))
        c.reject(ImportError::Decode,"FLAC frame sequence is discontinuous");
    if(c.frames>std::uint64_t(c.info.rate)*300 || h.blocksize>std::uint64_t(c.info.rate)*300-c.frames)
        c.reject(ImportError::DurationLimit,"FLAC audio exceeds 300 seconds");
    if(c.info.frames && (c.frames>c.info.frames || h.blocksize>c.info.frames-c.frames))
        c.reject(ImportError::Decode,"FLAC decoded frame count exceeds STREAMINFO");
    if(c.planes && (c.frames>c.reserved || h.blocksize>c.reserved-c.frames))
        c.reject(ImportError::Decode,"FLAC decoded frame count changed between preparation and decoding");
    if(c.failed)return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
    if(c.planes)for(unsigned channel=0;channel<std::min(c.info.channels,2u);++channel) {
        // libFLAC's block scratch includes all channels; retained PCM only has front L/R.
        auto* destination=(*c.planes)[channel].data()+c.frames;
        for(unsigned i=0;i<h.blocksize;++i)destination[i]=std::bit_cast<std::int32_t>(
            static_cast<std::uint32_t>(samples[channel][i])<<(32-c.info.depth));
    }
    c.frames+=h.blocksize;++c.blocks;return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}
void error(const FLAC__StreamDecoder*,FLAC__StreamDecoderErrorStatus,void* client) {
    static_cast<DecodeContext*>(client)->reject(ImportError::Decode,"FLAC frame/CRC or stream synchronization error");
}
ImportStatus pass(DecodeContext& c) {
    auto release=[](FLAC__StreamDecoder* p){if(!codecAllocationFailed())FLAC__stream_decoder_delete(p);};
    using Decoder=std::unique_ptr<FLAC__StreamDecoder,decltype(release)>;
    Decoder decoder(FLAC__stream_decoder_new(),release);
    if(!decoder)return {ImportError::Allocation,"Could not allocate the FLAC decoder"};
    if(!FLAC__stream_decoder_set_md5_checking(decoder.get(),true))return {ImportError::Decode,"Could not enable FLAC integrity checking"};
    auto initialized=FLAC__stream_decoder_init_stream(decoder.get(),read,nullptr,tell,length,eof,write,metadata,error,&c);
    if(initialized!=FLAC__STREAM_DECODER_INIT_STATUS_OK)return {ImportError::Decode,"Could not initialize the FLAC decoder"};
    const bool processed=FLAC__stream_decoder_process_until_end_of_stream(decoder.get());
    const auto state=FLAC__stream_decoder_get_state(decoder.get());
    FLAC__uint64 consumed=0;const bool positionKnown=FLAC__stream_decoder_get_decode_position(decoder.get(),&consumed);
    const bool md5Okay=FLAC__stream_decoder_finish(decoder.get());
    if(c.source.cancelled())return {ImportError::Cancelled,"FLAC decoding cancelled"};
    if(c.failed)return c.status;
    if(!processed || state!=FLAC__STREAM_DECODER_END_OF_STREAM || !c.metadata || !c.frames)
        return {ImportError::Decode,"FLAC did not reach a clean decoded end"};
    if(!md5Okay)return {ImportError::Decode,"FLAC decoded content does not match its MD5"};
    if(!positionKnown || consumed!=c.source.size)return {ImportError::Decode,"FLAC has incomplete or unconsumed trailing data"};
    if(c.info.frames && c.frames!=c.info.frames)return {ImportError::Decode,"FLAC decoded frame count disagrees with STREAMINFO"};
    return {};
}
}
DecodeResult decodeFlac(const ByteSource& source,const CodecInfo& info) {
    if(info.container!=Container::Flac || info.encoding!=Encoding::Flac || !info.rate || info.rate>192000 ||
       !info.channels || info.channels>8 || (info.depth!=8 && info.depth!=16 && info.depth!=24) ||
       info.frames>std::uint64_t(info.rate)*300)
        return {{ImportError::Malformed,"Invalid prepared FLAC description"},{}};
    auto frames=info.frames;
    if(!frames) {
        // Optional count absent: bounded block-only scan before reserving one full PCM allocation.
        DecodeContext counting{source,info};if(auto status=pass(counting);!status)return {status,{}};
        frames=counting.frames;
    }
    auto channels=std::min(info.channels,2u);
    if(frames>512ull*1024*1024/(4*channels))return {{ImportError::MemoryLimit,"FLAC playable audio exceeds 512 MiB"},{}};
    DecodedAudio audio;audio.rate=info.rate;audio.channels=channels;audio.sourceChannels=info.channels;audio.depth=info.depth;
    audio.frames=audio.rawFrames=audio.validEnd=frames;audio.decoder="libFLAC 1.5.0 strict streaming";
    if(info.channels>2)audio.warnings|=frontPairWarning;
    auto& planes=std::get<IntegerPlanes>(audio.pcm);
    for(unsigned channel=0;channel<channels;++channel)planes[channel].resize(frames);
    DecodeContext decoding{source,info,&planes,frames};
    if(auto status=pass(decoding);!status)return {status,{}};
    if(decoding.frames!=frames)return {{ImportError::Decode,"FLAC decoded length changed"},{}};
    return {{},std::move(audio)};
}
}
