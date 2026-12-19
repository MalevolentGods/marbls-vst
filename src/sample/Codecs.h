// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "SampleAsset.h"
#include <optional>
#include <span>
namespace marbls::sample {
enum class ImportError { None, Unsupported, Malformed, Truncated, Decode, SourceLimit,
    DurationLimit, MemoryLimit, Cancelled, ChangedSource, IO, Allocation, IdentityMismatch };
struct ImportStatus {
    ImportError error=ImportError::None;
    const char* message="";
    explicit operator bool() const noexcept { return error==ImportError::None; }
};
// Borrowed stable, read-only source. The worker owns the descriptor and lifetime.
struct ByteSource {
    void* context{};
    std::uint64_t size{};
    bool (*readAt)(void*,std::uint64_t,std::span<std::byte>) noexcept{};
    bool (*isCancelled)(void*) noexcept{};
    const char* localPath{}; // Optional stable local pathname for AVFoundation metadata preflight only.
    bool cancelled() const noexcept { return isCancelled && isCancelled(context); }
    bool read(std::uint64_t offset,std::span<std::byte> out) const noexcept {
        return offset<=size && out.size()<=size-offset && !cancelled() && readAt && readAt(context,offset,out);
    }
};
enum class Container { Wave, Aiff, Flac, Ogg, Mpeg, Mp4, Adts };
enum class Encoding { IntegerPcm, FloatPcm, Flac, Vorbis, Mp3, Aac, Alac };
struct CodecInfo {
    Container container=Container::Wave;
    Encoding encoding=Encoding::IntegerPcm;
    std::uint32_t rate{},channels{},depth{},containerDepth{};
    std::uint64_t frames{},dataOffset{},dataBytes{}; // frames=0 only for optional compressed counts.
    bool littleEndian{},unsigned8{};
    std::array<std::uint8_t,16> md5{};
    std::uint64_t rawFrames{},priming{},remainder{};
    bool hasGapless{};
};
struct ProbeResult { ImportStatus status;std::optional<CodecInfo> info; };
inline constexpr std::uint32_t frontPairWarning=1,nonFiniteWarning=2;
struct DecodedAudio {
    std::uint32_t rate{},channels{},sourceChannels{},depth{},warnings{};
    std::uint64_t frames{},rawFrames{},validStart{},validEnd{},priming{},remainder{},sanitized{};
    Pcm pcm;
    const char* decoder="";
};
struct DecodeResult { ImportStatus status;std::optional<DecodedAudio> audio; };
ProbeResult probe(const ByteSource&);
DecodeResult decodePcm(const ByteSource&,const CodecInfo&);
DecodeResult decodeFlac(const ByteSource&,const CodecInfo&);
ProbeResult probeVorbis(const ByteSource&);
DecodeResult decodeVorbis(const ByteSource&,const CodecInfo&);
ProbeResult probeCompressed(const ByteSource&);
ProbeResult probeAppleContainer(const ByteSource&);
ProbeResult describeApple(const ByteSource&,CodecInfo);
DecodeResult decodeCompressed(const ByteSource&,const CodecInfo&);
DecodeResult decodeAudio(const ByteSource&);
}
