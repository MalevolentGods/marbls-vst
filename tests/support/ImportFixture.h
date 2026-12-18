// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "TestHarness.h"
#include "sample/Codecs.h"
#include <bit>
#include <cmath>
#include <fcntl.h>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>
namespace marbls::test {
struct ImportFixture {
    const char* id;const char* family;const char* codec;const char* file;const char* oracle;const char* expected;
    unsigned rate,channels,depth;std::uint64_t frames;bool resource;
    unsigned decoderLeadFrames;
};
inline constexpr ImportFixture importFixtures[]{
#include "FixtureIndex.inc"
};
// Test descriptor adapter, not the production source-stability transaction.
class FixtureSource {
    int descriptor_=-1;
    std::uint64_t size_{};
    std::string path_;
public:
    explicit FixtureSource(const char* relative) {
        path_=std::string(MARBLS_FIXTURE_ROOT)+"/"+relative;
        descriptor_=::open(path_.c_str(),O_RDONLY);REQUIRE(descriptor_>=0);
        struct stat info{};REQUIRE(::fstat(descriptor_,&info)==0);size_=info.st_size;
    }
    ~FixtureSource(){if(descriptor_>=0)::close(descriptor_);}
    FixtureSource(const FixtureSource&)=delete;
    sample::ByteSource source() noexcept {
        return {this,size_,[](void* p,std::uint64_t pos,std::span<std::byte> bytes) noexcept {
            auto& self=*static_cast<FixtureSource*>(p);
            while(!bytes.empty()) {
                auto n=::pread(self.descriptor_,bytes.data(),bytes.size(),static_cast<off_t>(pos));
                if(n<0 && errno==EINTR) continue;
                if(n<=0)return false;
                pos+=n;bytes=bytes.subspan(static_cast<std::size_t>(n));
            }
            return true;
        },nullptr,path_.c_str()};
    }
};
inline double pcmAt(const sample::DecodedAudio& a,unsigned channel,std::uint64_t frame) {
    if(auto* p=std::get_if<sample::IntegerPlanes>(&a.pcm))return (*p)[channel][frame]/2147483648.;
    return std::get<sample::FloatPlanes>(a.pcm)[channel][frame];
}
inline void compareLossless(const ImportFixture& f,const sample::DecodedAudio& a) {
    REQUIRE(a.rate==f.rate && a.channels==std::min(f.channels,2u) && a.sourceChannels==f.channels);
    REQUIRE(a.frames==f.frames && a.frames>0 && a.depth==f.depth);
    REQUIRE(a.rawFrames>=a.frames && a.validEnd-a.validStart==a.frames);
    if(std::string_view(f.codec)=="float" || std::string_view(f.codec)=="fl32") REQUIRE(std::holds_alternative<sample::FloatPlanes>(a.pcm));
    else REQUIRE(std::holds_alternative<sample::IntegerPlanes>(a.pcm));
    auto planeSize=[&](unsigned c){return std::visit([&](const auto& planes){return planes[c].size();},a.pcm);};
    REQUIRE(planeSize(0)==a.frames && planeSize(1)==(a.channels==2?a.frames:0));
    std::ifstream oracle(std::string(MARBLS_FIXTURE_ROOT)+"/"+f.oracle,std::ios::binary);REQUIRE(oracle.good());
    for(std::uint64_t frame=0;frame<a.frames;++frame) for(unsigned channel=0;channel<f.channels;++channel) {
        std::array<unsigned char,8> bytes{};oracle.read(reinterpret_cast<char*>(bytes.data()),8);REQUIRE(oracle.good());
        std::uint64_t bits=0;for(unsigned b=0;b<8;++b)bits|=std::uint64_t(bytes[b])<<(8*b);
        auto expected=std::bit_cast<double>(bits);if(!std::isfinite(expected))expected=0;
        if(channel>=a.channels)continue;
        auto actual=pcmAt(a,channel,frame);REQUIRE(std::isfinite(actual));
        if(std::holds_alternative<sample::IntegerPlanes>(a.pcm)) {
            if(actual!=expected)std::cout << "INTEGER DIFFERENCE " << f.id << " frame=" << frame << " channel=" << channel
                << " source_steps=" << std::ldexp(actual-expected,f.depth-1) << '\n';
            REQUIRE(actual==expected);
        }
        else REQUIRE(std::abs(actual-expected)<=1e-6);
    }
    REQUIRE(oracle.peek()==std::char_traits<char>::eof());
}
inline void compareLossy(const ImportFixture& f,const sample::DecodedAudio& a) {
    REQUIRE(a.rate==f.rate && a.channels==f.channels && a.sourceChannels==f.channels && a.channels<=2);
    REQUIRE(std::holds_alternative<sample::FloatPlanes>(a.pcm));
    REQUIRE(a.frames>0);
    REQUIRE(a.rawFrames>=a.frames && a.validEnd-a.validStart==a.frames);
    const auto& planes=std::get<sample::FloatPlanes>(a.pcm);
    REQUIRE(planes[0].size()==a.frames && planes[1].size()==(a.channels==2?a.frames:0));
    for(unsigned c=0;c<a.channels;++c)for(auto value:planes[c])REQUIRE(std::isfinite(value));
    std::ifstream oracle(std::string(MARBLS_FIXTURE_ROOT)+"/"+f.oracle,std::ios::binary);REQUIRE(oracle.good());
    long double errorPower=0,referencePower=0;std::uint64_t compared=0;
    for(std::uint64_t frame=0;frame<f.frames;++frame)for(unsigned channel=0;channel<f.channels;++channel) {
        std::array<unsigned char,8> bytes{};oracle.read(reinterpret_cast<char*>(bytes.data()),8);REQUIRE(oracle.good());
        std::uint64_t bits=0;for(unsigned b=0;b<8;++b)bits|=std::uint64_t(bytes[b])<<(8*b);
        const double expected=std::bit_cast<double>(bits);REQUIRE(std::isfinite(expected));
        if(frame<f.decoderLeadFrames || frame-f.decoderLeadFrames>=a.frames)continue;
        const long double difference=pcmAt(a,channel,frame-f.decoderLeadFrames)-expected;
        errorPower+=difference*difference;referencePower+=static_cast<long double>(expected)*expected;++compared;
    }
    REQUIRE(compared && oracle.peek()==std::char_traits<char>::eof());
    // Fixed, separately characterized Apple MP3 convention when no gapless tag exists:
    // its decoder removes 529 frames and AudioConverter retains an equal zero tail.
    // No signal-dependent alignment, and every retained trailing sample is checked.
    if(f.decoderLeadFrames) {
        REQUIRE(f.decoderLeadFrames==529 && a.priming==0 && a.frames==f.frames && f.frames>529);
        for(auto frame=f.frames-529;frame<a.frames;++frame)for(unsigned c=0;c<a.channels;++c)
            REQUIRE(pcmAt(a,c,frame)==0);
    }
    const auto rms=std::sqrt(errorPower/compared),reference=std::sqrt(referencePower/compared);
    std::cout << "COMPARE " << f.id << " frames=" << a.frames << " oracle_frames=" << f.frames
        << " fixed_reference_lead=" << f.decoderLeadFrames
        << " normalized_rms=" << double(rms/std::max(reference,1e-12L)) << " absolute_rms=" << double(rms) << '\n';
    REQUIRE((a.frames>f.frames?a.frames-f.frames:f.frames-a.frames)<=1);
    if(reference==0)REQUIRE(rms<=1e-6L);
    else REQUIRE(rms/std::max(reference,1e-12L)<=.001L);
}
inline int runCompressedFixture(const ImportFixture& f) {
    return run(f.id,[&] {
        FixtureSource file(f.file);auto result=sample::decodeAudio(file.source());
        if(std::string_view(f.expected)=="accept") {
            if(!result.status)throw std::runtime_error(std::string("accepted fixture rejected: ")+result.status.message);
            REQUIRE(result.status && result.audio);
            if(std::string_view(f.codec)=="alac")compareLossless(f,*result.audio);
            else compareLossy(f,*result.audio);
        } else {
            REQUIRE(!result.status && !result.audio && std::string_view(result.status.message).size()>0);
            auto name=std::string_view(f.id);
            if(name.find("truncated")!=name.npos || name.find("crc")!=name.npos || name.find("granule")!=name.npos)
                REQUIRE(result.status.error!=sample::ImportError::Unsupported);
        }
    });
}
inline int runImportFixture(const ImportFixture& f) {
    return run(f.id,[&] {
        FixtureSource file(f.file);auto result=sample::decodeAudio(file.source());
        if(std::string_view(f.expected)=="accept") {
            REQUIRE(result.status && result.audio);compareLossless(f,*result.audio);
            if(f.channels>2) REQUIRE(result.audio->warnings&sample::frontPairWarning);
            else REQUIRE(!(result.audio->warnings&sample::frontPairWarning));
        } else {
            REQUIRE(!result.status && !result.audio);REQUIRE(std::string_view(result.status.message).size()>0);
            auto name=std::string_view(f.id);
            if(name.find("truncated")!=name.npos || name.find("crc")!=name.npos ||
               name.find("md5")!=name.npos || name.find("frame-count")!=name.npos)
                REQUIRE(result.status.error!=sample::ImportError::Unsupported);
        }
    });
}
}
