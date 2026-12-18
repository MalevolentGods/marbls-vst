// SPDX-License-Identifier: AGPL-3.0-only
#include "TestHarness.h"
#include "RealtimeGuards.h"
#include "state/MediaIdentity.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
using namespace marbls;
namespace {
std::string hex(const state::Digest& d) {
    std::string text;for(auto byte:d) {text+="0123456789abcdef"[byte>>4];text+="0123456789abcdef"[byte&15];}return text;
}
sample::DecodedAudio mono(std::initializer_list<std::int32_t> values) {
    sample::DecodedAudio a;a.rate=48000;a.channels=a.sourceChannels=1;a.depth=32;
    a.frames=a.rawFrames=a.validEnd=values.size();a.pcm=sample::IntegerPlanes{{std::vector<std::int32_t>(values),{}}};return a;
}
struct Bytes {
    std::vector<std::byte> data;std::size_t largestRead{},reads{};bool cancel{};
    sample::ByteSource source() {
        return {this,data.size(),[](void* p,std::uint64_t offset,std::span<std::byte> out) noexcept {
            auto& b=*static_cast<Bytes*>(p);b.largestRead=std::max(b.largestRead,out.size());++b.reads;
            std::memcpy(out.data(),b.data.data()+offset,out.size());return true;
        },[](void* p) noexcept {return static_cast<Bytes*>(p)->cancel;}};
    }
};
}
int main() {
    int failures=0;
    failures+=test::run("canonical float64 identity independent known digest and integer low bits",[] {
        auto a=mono({0,1,std::numeric_limits<std::int32_t>::min(),std::numeric_limits<std::int32_t>::max()});
        auto result=state::identifyAudio(a);REQUIRE(result.status);
        // Independently computed with Python hashlib and little-endian struct.pack.
        REQUIRE(hex(result.identity.audio)=="a811068865391b705dc8c2eab06f6db32109b02c9f220b7f97c5e588a96feec9");
        REQUIRE(result.identity.rate==48000 && result.identity.frames==4 && result.identity.layout==state::Layout::Mono);
        auto b=a;std::get<sample::IntegerPlanes>(b.pcm)[0][1]=2;
        REQUIRE(state::identifyAudio(b).identity.audio!=result.identity.audio);
        REQUIRE(std::get<sample::IntegerPlanes>(a.pcm)[0][1]==1);
    });
    failures+=test::run("exact cross-representation identity includes rate frames layout channel order",[] {
        auto integer=mono({1073741824,-1073741824,0});auto floating=integer;
        floating.depth=32;floating.pcm=sample::FloatPlanes{{{.5f,-.5f,-0.f},{}}};
        auto a=state::identifyAudio(integer),b=state::identifyAudio(floating);REQUIRE(a.status && b.status);
        REQUIRE(a.identity==b.identity);REQUIRE(!std::signbit(std::get<sample::FloatPlanes>(floating.pcm)[0][2]));
        floating.rate=44100;REQUIRE(state::identifyAudio(floating).identity.audio!=a.identity.audio);
        floating.rate=48000;floating.channels=floating.sourceChannels=2;
        std::get<sample::FloatPlanes>(floating.pcm)[1]={.1f,.2f,.3f};
        auto stereo=state::identifyAudio(floating);REQUIRE(stereo.status && stereo.identity.audio!=a.identity.audio);
        std::swap(std::get<sample::FloatPlanes>(floating.pcm)[0],std::get<sample::FloatPlanes>(floating.pcm)[1]);
        REQUIRE(state::identifyAudio(floating).identity.audio!=stereo.identity.audio);
    });
    failures+=test::run("nonfinite sanitization counted finite overs preserved and zero canonicalized",[] {
        auto audio=mono({0,0,0,0,0,0});audio.pcm=sample::FloatPlanes{{
            {std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),
             std::numeric_limits<float>::quiet_NaN(),2.f,-3.f,-0.f},{}}};
        auto result=state::identifyAudio(audio);REQUIRE(result.status && audio.sanitized==3);
        REQUIRE(audio.warnings&sample::nonFiniteWarning);
        REQUIRE(std::get<sample::FloatPlanes>(audio.pcm)[0]==std::vector<float>({0,0,0,2,-3,0}));
        REQUIRE(!std::signbit(std::get<sample::FloatPlanes>(audio.pcm)[0][5]));
        REQUIRE(state::identifyAudio(audio).identity==result.identity && audio.sanitized==3);
    });
    failures+=test::run("file byte identity is independent and streamed in bounded chunks",[] {
        Bytes bytes;for(char c:std::string("abc"))bytes.data.push_back(std::byte(c));
        auto result=state::hashFile(bytes.source());REQUIRE(result.status && result.bytes==3);
        REQUIRE(hex(result.digest)=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        bytes.data[0]=std::byte('d');auto changed=state::hashFile(bytes.source());
        REQUIRE(changed.status && changed.digest!=result.digest);
        bytes.data.resize(2*1024*1024);REQUIRE(state::hashFile(bytes.source()).status);
        REQUIRE(bytes.largestRead<=65536 && bytes.reads>1);
        bytes.cancel=true;REQUIRE(state::hashFile(bytes.source()).status.error==sample::ImportError::Cancelled);
    });
    failures+=test::run("identity uses no additional full PCM copy and validates shape",[] {
        auto audio=mono({1,2,3});REQUIRE(state::identifyAudio(audio).status); // Warm system hash provider.
        test::resetGuards();state::IdentityResult result;
        {test::RealtimeScope observeAllocations;result=state::identifyAudio(audio);}
        REQUIRE(result.status && test::guardCounts().clean());
        audio.frames=4;REQUIRE(!state::identifyAudio(audio).status);
        audio.frames=3;audio.rate=192001;REQUIRE(!state::identifyAudio(audio).status);
    });
    failures+=test::run("provenance retains original bytes decoder layout and trim conventions",[] {
        auto audio=mono({1,2,3});audio.channels=2;audio.sourceChannels=8;audio.depth=24;
        std::get<sample::IntegerPlanes>(audio.pcm)[1]={4,5,6};
        audio.rawFrames=8;audio.validStart=2;audio.validEnd=5;audio.priming=2;audio.remainder=3;
        audio.decoder="controlled decoder v1";audio.sanitized=7;
        sample::CodecInfo info;info.container=sample::Container::Flac;info.encoding=sample::Encoding::Flac;
        info.rate=48000;info.channels=8;info.depth=24;
        state::FileDigestResult file;file.bytes=1024;file.digest[0]=17;
        auto result=state::describeSource(info,audio,file,"25G83");REQUIRE(result.status);
        auto& p=result.provenance;REQUIRE(p.originalFile==file.digest && p.originalBytes==1024);
        REQUIRE(p.originalChannels==8 && p.selectedChannels==std::array<std::uint32_t,2>{0,1});
        REQUIRE(p.validStart==2 && p.validFrames==3 && p.rawFrames==8 && p.priming==2 && p.remainder==3 && p.sanitized==7);
        REQUIRE(p.decoder.view()=="controlled decoder v1" && p.osBuild.view()=="25G83");
        auto relinked=file;relinked.digest[0]=18;REQUIRE(p.originalFile!=relinked.digest);
        audio.validEnd=9;REQUIRE(!state::describeSource(info,audio,file,"25G83").status);
    });
    failures+=test::run("cancellation interrupts analysis before traversing the full PCM",[] {
        auto audio=mono({0});audio.frames=audio.rawFrames=audio.validEnd=100000;
        audio.pcm=sample::FloatPlanes{{std::vector<float>(audio.frames,std::numeric_limits<float>::quiet_NaN()),{}}};
        unsigned polls=0;
        sample::ByteSource cancellation{&polls,0,nullptr,[](void* p) noexcept {return ++*static_cast<unsigned*>(p)>1;}};
        auto result=state::identifyAudio(audio,&cancellation);
        REQUIRE(result.status.error==sample::ImportError::Cancelled && audio.sanitized<audio.frames);
    });
    return failures?1:0;
}
