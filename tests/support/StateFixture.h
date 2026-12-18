// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "control/MarblesEngine.h"
#include "state/StateCodec.h"
#include "TestHarness.h"
#include <algorithm>
#include <vector>
namespace marbls::test {
inline state::GeneratorArchive coreArchive(control::MarblesEngine& engine) {
    control::EngineSnapshot snapshot;engine.save(snapshot);REQUIRE(snapshot.size>0);
    state::GeneratorArchive archive;archive.size=snapshot.size;
    std::copy_n(snapshot.bytes.begin(),snapshot.size,archive.bytes.begin());return archive;
}
inline state::PatchState savedPatch() {
    state::PatchState p;
    control::MarblesEngine engine;engine.init(0x12345678);
    p.working.initialRestart=coreArchive(engine);
    control::EngineParameters parameters;parameters.clock=1;parameters.model=4;parameters.rate=30;
    control::EngineInput input;control::EngineOutput output;
    for(int i=0;i<400;++i) engine.process(parameters,input,output);
    p.working.engine=coreArchive(engine);
    p.hasSample=true;p.sample.rate=48000;p.sample.frames=96000;p.sample.layout=state::Layout::LeftRight;p.sample.audio[0]=41;
    p.media.kind=state::ReferenceKind::ExternalFile;p.media.playable=p.sample;p.media.location.set("/owned/音楽/sample.wav");p.media.referencedFile[0]=31;
    p.provenance.originalFile[0]=21;p.provenance.originalBytes=768044;p.provenance.container.set("RIFF");p.provenance.codec.set("PCM");
    p.provenance.decoder.set("fixture/1");p.provenance.osBuild.set("25G83");p.provenance.bits=32;p.provenance.originalChannels=2;
    p.provenance.selectedChannels={0,1};p.provenance.rawFrames=96000;p.provenance.validFrames=96000;p.provenance.sanitized=2;
    p.region={3,95999};REQUIRE(state::equalSlices(p.sample,p.region,16,p.slices));p.slices.revision=5;
    p.acceptedRevision=p.completedRevision=p.working.completedRevision=7;
    p.working.seedSequence=0x1122334455667788;p.working.latestSeed=0x12345678;p.working.actionOrdinal=6;
    p.working.bridge.nativeTick=2000;p.working.bridge.hostSample=3000;p.working.bridge.nextOrdinal=123;
    p.working.bridge.partialCount=3;p.working.bridge.t={1,1,4,0,0};p.working.bridge.x={3,1,1,0,0};
    p.working.bridge.ppq={1,1.0000625,1.000125,0,0};p.working.bridge.previousGates={true,false,true};
    p.working.bridge.delayHead=31;p.working.bridge.delayCount=2;p.working.bridge.latency=8;p.working.bridge.lastPpq=1.25;p.working.bridge.contextValid=true;
    p.working.bridge.delayed[31]={3001,1999,121,{.25f,-.5f,1.5f,2.f},{true,false,true}};
    p.working.bridge.delayed[0]={3002,2000,122,{.75f,-1.f,3.5f,4.f},{false,true,false}};
    for(std::size_t i=0;i<55;++i) p.working.bridge.automationEndpoints[i]=double(i)/54;
    p.captured.present=true;p.captured.sample=p.sample;p.captured.region=p.region;p.captured.slices=p.slices;p.captured.controls=p.controls;
    p.captured.restart=p.working.initialRestart;p.captured.seedSequence=9;p.captured.latestSeed=43;p.captured.actionOrdinal=4;p.captured.revision=5;
    REQUIRE(state::validPatchValues(p));return p;
}
inline std::vector<std::uint8_t> encoded(const state::PatchState& p) {
    std::vector<std::uint8_t> bytes(state::maxPayloadBytes+state::stateHeaderBytes);
    auto result=state::encodeState(p,bytes);REQUIRE(result.error==state::StateError::None);
    REQUIRE(result.size<=bytes.size());bytes.resize(result.size);return bytes;
}
inline void put32(std::vector<std::uint8_t>& bytes,std::size_t offset,std::uint32_t value) {
    for(unsigned i=0;i<4;++i)bytes[offset+i]=std::uint8_t(value>>(8*i));
}
}
