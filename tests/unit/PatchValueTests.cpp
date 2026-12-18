// SPDX-License-Identifier: AGPL-3.0-only
#include "state/PatchState.h"
#include "TestHarness.h"
#include <limits>
#include <type_traits>
using namespace marbls::state;
SampleIdentity sample(std::uint64_t frames=101) {
    SampleIdentity s; s.rate=48000;s.frames=frames;s.layout=Layout::LeftRight;s.audio[0]=1;return s;
}
PatchState loaded() {
    PatchState p;p.hasSample=true;p.sample=sample();p.region={0,101};
    p.media.kind=ReferenceKind::ExternalFile;p.media.location.set("/owned/fixture.wav");p.media.playable=p.sample;
    REQUIRE(equalSlices(p.sample,p.region,16,p.slices));return p;
}
int main() {
    int result=0;
    result |= marbls::test::run("bounded value-only default patch", [] {
        REQUIRE(std::is_trivially_copyable_v<PatchState>);
        REQUIRE(sizeof(PatchState)<1024*1024);
        PatchState p;REQUIRE(validPatchValues(p));REQUIRE(!p.hasSample && !p.captured.present);
        REQUIRE(p.working.engine.bytes.size()==32768 && p.working.bridge.delayed.size()==32);
        p.schema=2;REQUIRE(!validPatchValues(p));
    });
    result |= marbls::test::run("sample size rate duration and channel invariants", [] {
        REQUIRE(validSample(sample()));
        auto s=sample(48000*300);REQUIRE(validSample(s));++s.frames;REQUIRE(!validSample(s));
        s=sample();s.frames=0;REQUIRE(!validSample(s));s=sample();s.rate=0;REQUIRE(!validSample(s));
        s=sample();s.rate=192001;REQUIRE(!validSample(s));s=sample();s.schema=2;REQUIRE(!validSample(s));
        s=sample();s.layout=Layout(3);REQUIRE(!validSample(s));
        s=sample(std::numeric_limits<std::uint64_t>::max());REQUIRE(!validSample(s));
        s=sample(192000*300);s.rate=192000;REQUIRE(validSample(s)); // Max legal stereo <512 MiB.
    });
    result |= marbls::test::run("source-frame geometry and short-file slicing", [] {
        for(auto frames : {1ull,2ull,17ull,101ull,57600000ull}) for(unsigned count : {1,16,64}) {
            auto s=sample(frames);s.rate=192000;Region region{0,frames};SliceMap slices;
            REQUIRE(equalSlices(s,region,count,slices));REQUIRE(validGeometry(s,region,slices));
            REQUIRE(slices.count==std::min<std::uint64_t>(count,frames));
            for(unsigned i=0;i<=slices.count;++i) REQUIRE(slices.boundaries[i]==i*frames/slices.count);
            auto broken=slices;broken.boundaries[1]=broken.boundaries[0];REQUIRE(!validGeometry(s,region,broken));
            broken=slices;broken.count=65;REQUIRE(!validGeometry(s,region,broken));
            auto before=slices;REQUIRE(!equalSlices(s,{frames,frames},count,slices));REQUIRE(slices==before);
        }
        auto s=sample();SliceMap slices;REQUIRE(equalSlices(s,{7,97},16,slices));
        REQUIRE(slices.boundaries[0]==7 && slices.boundaries[16]==97);
        REQUIRE(!equalSlices(s,{0,102},16,slices));REQUIRE(!equalSlices(s,{0,101},0,slices));
        REQUIRE(!equalSlices(s,{0,101},65,slices));
    });
    result |= marbls::test::run("media captures and revision consistency", [] {
        auto p=loaded();REQUIRE(validPatchValues(p));
        p.media.playable.frames++;REQUIRE(!validPatchValues(p));p=loaded();
        p.media.kind=ReferenceKind(99);REQUIRE(!validPatchValues(p));p=loaded();
        p.completedRevision=1;REQUIRE(!validPatchValues(p));p=loaded();
        p.working.bridge.partialCount=5;REQUIRE(!validPatchValues(p));p=loaded();
        p.working.bridge.delayCount=33;REQUIRE(!validPatchValues(p));p=loaded();
        p.working.engine.size=32769;REQUIRE(!validPatchValues(p));p=loaded();
        p.working.bridge.tempo=std::numeric_limits<double>::quiet_NaN();REQUIRE(!validPatchValues(p));p=loaded();
        p.captured.present=true;p.captured.sample=p.sample;p.captured.region=p.region;p.captured.slices=p.slices;p.captured.controls=p.controls;
        REQUIRE(validPatchValues(p));p.captured.sample.audio[0]^=1;REQUIRE(!validPatchValues(p));
        p=loaded();p.media.location.size=4097;REQUIRE(!validPatchValues(p));
        Text<4> bounded;REQUIRE(bounded.set("1234"));auto before=bounded;REQUIRE(!bounded.set("12345"));REQUIRE(bounded==before);
    });
    return result;
}
