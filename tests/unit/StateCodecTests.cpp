// SPDX-License-Identifier: AGPL-3.0-only
#include "StateFixture.h"
#include <cstring>
#include <fstream>
#include <filesystem>
using namespace marbls;
int main() {
    int result=0;
    for(const auto* fixture:{"state-v1-polyphony.bin","state-v2-beat-trigger.bin"})
        result |= test::run(std::string("unsupported development state preserves the destination: ")+fixture,[&] {
            std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path()/"fixtures"/fixture,std::ios::binary);
            REQUIRE(file.good());std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file),{}};
            auto restored=test::savedPatch();const auto before=restored;
            REQUIRE(state::decodeState(bytes,restored)==state::StateError::UnsupportedVersion);
            REQUIRE(restored==before);
        });
    result |= test::run("current scheduler continuation round trip", [] {
        auto restored=test::savedPatch();
        restored.working.beat.random={17,29,57};restored.working.initialBeat={7,11,13};
        restored.captured.beatRestart={19,23,31};restored.working.beat.pending[7]=5;
        restored.working.beat.head=2;restored.working.beat.lanes[2]={7.5,.25,2,true};
        restored.working.beat.latestX={-3,2,1};restored.working.beat.expectedPpq=4.25;restored.working.beat.running=true;
        REQUIRE(plugin::setParameter(restored.controls,0x34c,2));REQUIRE(plugin::setParameter(restored.controls,0x34d,.25));
        state::PatchState again;REQUIRE(state::decodeState(test::encoded(restored),again)==state::StateError::None);REQUIRE(again==restored);
        restored.working.beat.head=32;std::vector<std::uint8_t> out(state::maxPayloadBytes+20);REQUIRE(state::encodeState(restored,out).error==state::StateError::InvalidValue);
    });
    result |= test::run("current polyphony limits round trip", [] {
        auto restored=test::savedPatch();
        for(unsigned lane=0;lane<3;++lane){
            REQUIRE(plugin::setParameter(restored.controls,0x30b+lane*0x20,lane+1));
            REQUIRE(plugin::setParameter(restored.captured.controls,0x30b+lane*0x20,7-lane));
        }
        state::PatchState again;REQUIRE(state::decodeState(test::encoded(restored),again)==state::StateError::None);
        REQUIRE(again==restored);
    });
    result |= test::run("state wire identity endian and complete round trip", [] {
        auto source=test::savedPatch();const auto bytes=test::encoded(source);
        REQUIRE(bytes.size()>state::stateHeaderBytes && bytes.size()<=state::maxPayloadBytes+20);
        REQUIRE(std::string_view(reinterpret_cast<const char*>(bytes.data()),8)=="MMUCSTA1");
        REQUIRE(bytes[8]==3 && bytes[9]==0 && bytes[10]==0 && bytes[11]==0);
        const auto payload=bytes.size()-20;
        for(unsigned i=0;i<4;++i) REQUIRE(bytes[12+i]==std::uint8_t(payload>>(8*i)));
        state::PatchState restored;REQUIRE(state::decodeState(bytes,restored)==state::StateError::None);
        REQUIRE(restored==source); // Every declared value field, not only re-encoded bytes.
        REQUIRE(test::encoded(restored)==bytes);
        REQUIRE(restored.media.location.view()==source.media.location.view());
        REQUIRE(restored.provenance.originalFile!=restored.media.referencedFile);
        REQUIRE(restored.working.bridge.delayHead==31 && restored.working.bridge.delayed[31].ordinal==121);
        REQUIRE(restored.working.seedSequence==0x1122334455667788 && restored.captured.seedSequence==9);
        REQUIRE(restored.working.engine.bytes==source.working.engine.bytes);
        const std::array<std::uint8_t,9> standard{'1','2','3','4','5','6','7','8','9'};
        REQUIRE(state::stateChecksum(standard)==0xcbf43926); // CRC-32/ISO-HDLC.
    });
    result |= test::run("malformed bytes never partially replace state", [] {
        const auto bytes=test::encoded(test::savedPatch());auto target=test::savedPatch();
        REQUIRE(plugin::setParameter(target.controls,0x202,-30));const auto before=test::encoded(target);
        auto reject=[&](const std::vector<std::uint8_t>& bad) {
            REQUIRE(state::decodeState(bad,target)!=state::StateError::None);REQUIRE(test::encoded(target)==before);
        };
        for(auto size:{0ul,7ul,19ul,20ul,bytes.size()/2,bytes.size()-1}) reject({bytes.begin(),bytes.begin()+size});
        for(std::size_t i=0;i<bytes.size();i+=101) {auto bad=bytes;bad[i]^=0x80;reject(bad);}
        auto bad=bytes;test::put32(bad,8,99);REQUIRE(state::decodeState(bad,target)==state::StateError::UnsupportedVersion);reject(bad);
        bad=bytes;test::put32(bad,12,1048577);reject(bad);
        bad=bytes;bad.push_back(0);reject(bad);
        bad=bytes;bad[0]='x';reject(bad);
        // Header checksum cannot turn a semantically invalid schema into valid state.
        bad=bytes;test::put32(bad,20,99);test::put32(bad,16,state::stateChecksum(std::span(bad).subspan(20)));reject(bad);
    });
    result |= test::run("bounded UTF-8 and model validation before encoding", [] {
        REQUIRE(state::validUtf8("音楽/Reflections"));REQUIRE(state::validUtf8(""));
        for(auto bad:{std::string("\xc0\xaf",2),std::string("\xed\xa0\x80",3),std::string("\xf4\x90\x80\x80",4),std::string("\xe2\x82",2),std::string("x\0y",3)}) REQUIRE(!state::validUtf8(bad));
        auto p=test::savedPatch();std::vector<std::uint8_t> destination(state::maxPayloadBytes+20,0xa5);
        auto reject=[&] {const auto before=destination;REQUIRE(state::encodeState(p,destination).error!=state::StateError::None);REQUIRE(destination==before);};
        p.media.location.size=4097;reject();p=test::savedPatch();p.media.location.set(std::string("\xc0\xaf",2));reject();
        p=test::savedPatch();p.slices.count=65;reject();p=test::savedPatch();p.controls.values[0]=std::numeric_limits<double>::quiet_NaN();reject();
        p=test::savedPatch();p.working.engine.size=32769;reject();p=test::savedPatch();p.captured.restart.version=2;reject();
        p=test::savedPatch();auto small=std::span(destination).first(16);REQUIRE(state::encodeState(p,small).error!=state::StateError::None);
    });
    result |= test::run("bounded parser rejects malformed fields with a valid checksum", [] {
        const auto patch=test::savedPatch();const auto bytes=test::encoded(patch);
        auto destination=patch;REQUIRE(plugin::setParameter(destination.controls,0x202,-27));const auto before=destination;
        auto reject=[&](std::vector<std::uint8_t> bad) {
            test::put32(bad,12,static_cast<std::uint32_t>(bad.size()-20));
            test::put32(bad,16,state::stateChecksum(std::span(bad).subspan(20)));
            REQUIRE(state::decodeState(bad,destination)!=state::StateError::None);REQUIRE(destination==before);
        };
        const auto path=patch.media.location.view();
        const auto start=std::search(bytes.begin(),bytes.end(),path.begin(),path.end(),
            [](std::uint8_t byte,char character) {return byte==static_cast<std::uint8_t>(character);});
        REQUIRE(start!=bytes.end());
        const auto offset=static_cast<std::size_t>(start-bytes.begin());
        auto bad=bytes;test::put32(bad,offset-4,4097);reject(bad);
        bad=bytes;bad[offset]=0xff;reject(bad);bad=bytes;bad[offset]=0;reject(bad);
        bad=bytes;bad[offset-5]=255;reject(bad); // Media reference kind.
        bad=bytes;bad[32]=2;reject(bad); // Boolean hasSample after three u32 version fields.
        std::vector<std::uint8_t> parameterPrefix(16);test::put32(parameterPrefix,0,plugin::parameterCount);test::put32(parameterPrefix,4,0x100);
        const auto parameters=std::search(bytes.begin(),bytes.end(),parameterPrefix.begin(),parameterPrefix.end());REQUIRE(parameters!=bytes.end());
        const auto parameterOffset=static_cast<std::size_t>(parameters-bytes.begin());
        bad=bytes;test::put32(bad,parameterOffset,0xffffffff);reject(bad);
        bad=bytes;test::put32(bad,parameterOffset+4,0xffffffff);reject(bad);
        bad=bytes;test::put32(bad,parameterOffset+16,0x100);reject(bad); // Duplicate ID.
        std::vector<std::uint8_t> corePrefix(16);test::put32(corePrefix,0,1);test::put32(corePrefix,4,patch.working.engine.size);
        std::copy_n(patch.working.engine.bytes.begin(),8,corePrefix.begin()+8);
        const auto core=std::search(bytes.begin(),bytes.end(),corePrefix.begin(),corePrefix.end());REQUIRE(core!=bytes.end());
        const auto coreOffset=static_cast<std::size_t>(core-bytes.begin());
        bad=bytes;test::put32(bad,coreOffset+4,32769);reject(bad);
        bad=bytes;test::put32(bad,coreOffset,2);reject(bad);
        bad=bytes;bad[coreOffset+8+23]=1;reject(bad); // Noncanonical core f32 slot.
        bad=bytes;bad.resize(coreOffset+100);reject(bad); // Valid envelope/checksum, truncated field archive.
    });
    result |= test::run("unknown required versions have an actionable error", [] {
        auto patch=test::savedPatch();auto bytes=test::encoded(patch);
        test::put32(bytes,20,2);test::put32(bytes,16,state::stateChecksum(std::span(bytes).subspan(20)));
        state::PatchState destination;
        REQUIRE(state::decodeState(bytes,destination)==state::StateError::UnsupportedVersion);
        std::vector<std::uint8_t> output(state::maxPayloadBytes+20);
        patch.algorithm=2;REQUIRE(state::encodeState(patch,output).error==state::StateError::UnsupportedVersion);
        patch=test::savedPatch();patch.working.engine.version=2;
        REQUIRE(state::encodeState(patch,output).error==state::StateError::UnsupportedVersion);
    });
    return result;
}
