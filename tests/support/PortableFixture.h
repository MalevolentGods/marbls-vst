// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "StateFixture.h"
#include "AssetFixture.h"
#include "state/MediaIdentity.h"
#include "state/PortablePreset.h"
#include <bit>
#include <filesystem>
#include <fstream>
#include <functional>
#include <unistd.h>
namespace marbls::test {
namespace portable {
namespace fs=std::filesystem;
inline std::vector<std::byte> read(const fs::path& path){std::ifstream in(path,std::ios::binary);REQUIRE(in);std::vector<std::byte> bytes(fs::file_size(path));in.read(reinterpret_cast<char*>(bytes.data()),bytes.size());REQUIRE(in);return bytes;}
inline void write(const fs::path& path,std::span<const std::byte> bytes){std::ofstream out(path,std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());out.close();REQUIRE(out);}
inline sample::ByteSource source(std::vector<std::byte>& bytes){return {&bytes,bytes.size(),[](void* p,std::uint64_t at,std::span<std::byte> out)noexcept{auto& b=*static_cast<std::vector<std::byte>*>(p);std::copy_n(b.begin()+at,out.size(),out.begin());return true;}};}
inline std::uint64_t little(std::span<const std::byte> bytes,unsigned at,unsigned n){REQUIRE(at+n<=bytes.size());std::uint64_t value=0;for(unsigned i=0;i<n;++i)value|=std::uint64_t(std::to_integer<unsigned>(bytes[at+i]))<<(8*i);return value;}
inline void put(std::span<std::byte> bytes,unsigned at,std::uint64_t value,unsigned n){REQUIRE(at+n<=bytes.size());for(unsigned i=0;i<n;++i)bytes[at+i]=std::byte(value>>(8*i));}
struct Rig {
    fs::path owned,original,destination;
    state::PatchState before=savedPatch();
    plugin::InstanceServices assets{96*MiB};
    std::unique_ptr<state::StateCoordinator> coordinator;
    sample::Generation generation;
    std::function<int(state::PresetStage,std::string_view,std::uint64_t)> action;
    bool cancelled=false;
    std::array<unsigned,10> visited{};
    explicit Rig(bool floating=false){
        char pattern[]="/tmp/marbls-portable-XXXXXX";const auto* p=::mkdtemp(pattern);REQUIRE(p);owned=p;original=owned/"source.wav";destination=owned/"sound.marbls";
        sample::DecodedAudio audio;audio.rate=48000;audio.channels=audio.sourceChannels=2;audio.frames=32768;
        if(floating){sample::FloatPlanes planes;for(unsigned c=0;c<2;++c){planes[c].resize(audio.frames);for(unsigned f=0;f<audio.frames;++f)planes[c][f]=(c?-1.f:1.f)*float(f%17)/8.f;}audio.pcm=std::move(planes);}
        else {sample::IntegerPlanes planes;for(unsigned c=0;c<2;++c){planes[c].resize(audio.frames);for(unsigned f=0;f<audio.frames;++f)planes[c][f]=c?std::int32_t(0xfedcba99-f):std::int32_t(0x12345679+f);}audio.pcm=std::move(planes);}
        auto identity=state::identifyAudio(audio);REQUIRE(identity.status);before.sample=identity.identity;before.media.playable=before.sample;before.media.location={};before.media.location.set(original.string());before.media.storage=floating?state::Storage::Float32Pcm:state::Storage::Int32Pcm;
        const std::uint32_t data=audio.frames*8;std::vector<std::byte> wave(44+data);auto literal=[&](unsigned at,std::string_view s){for(char c:s)wave[at++]=std::byte(c);};
        literal(0,"RIFF");put(wave,4,data+36,4);literal(8,"WAVEfmt ");put(wave,16,16,4);put(wave,20,floating?3:1,2);put(wave,22,2,2);put(wave,24,48000,4);put(wave,28,384000,4);put(wave,32,8,2);put(wave,34,32,2);literal(36,"data");put(wave,40,data,4);
        for(unsigned f=0;f<audio.frames;++f)for(unsigned c=0;c<2;++c){auto bits=floating?std::bit_cast<std::uint32_t>(std::get<sample::FloatPlanes>(audio.pcm)[c][f]):std::uint32_t(std::get<sample::IntegerPlanes>(audio.pcm)[c][f]);put(wave,44+f*8+c*4,bits,4);}write(original,wave);
        auto input=source(wave);auto hash=state::hashFile(input);REQUIRE(hash.status);before.media.referencedFile=hash.digest;before.media.referencedBytes=wave.size();before.provenance.originalFile=hash.digest;before.provenance.originalBytes=wave.size();before.provenance.rawFrames=before.provenance.validFrames=audio.frames;before.provenance.sanitized=0;
        before.region={3,audio.frames-1};REQUIRE(state::equalSlices(before.sample,before.region,7,before.slices));before.captured.sample=before.sample;before.captured.region=before.region;before.captured.slices=before.slices;
        before.working.bridge={};
        coordinator=std::make_unique<state::StateCoordinator>(before);REQUIRE(assets.bindWorker());struct Build {state::PatchState& p;sample::DecodedAudio& a;} build{before,audio};
        auto prepared=assets.prepare(data,data+4096,[](void* p)->std::unique_ptr<const sample::SampleAsset>{auto& b=*static_cast<Build*>(p);return std::make_unique<const sample::SampleAsset>(b.p.sample,b.p.provenance,std::move(b.a.pcm));},&build);REQUIRE(prepared && assets.activate(*prepared));generation=*prepared;
    }
    ~Rig(){assets.discardAfterQuiescence();std::error_code ignored;fs::remove_all(owned,ignored);}
    state::PresetOptions options(){return {this,[](void* p,state::PresetStage stage,std::string_view path,std::uint64_t units){auto& r=*static_cast<Rig*>(p);++r.visited[unsigned(stage)];return r.action?r.action(stage,path,units):0;},[](void* p){return static_cast<Rig*>(p)->cancelled;}};}
    state::PresetResult save(std::optional<state::PresetDestination> overwrite={}){state::PortablePreset preset(assets,*coordinator,options());return preset.save(destination.string(),generation,overwrite);}
    state::PatchState saved(){state::PatchState p;REQUIRE(coordinator->saveValues(p));return p;}
    void unchanged(){REQUIRE(saved()==before);}
    void noTemps(){for(const auto& e:fs::directory_iterator(owned))REQUIRE(e.path().filename().string().find(".tmp-")!=0);}
};
// Independent contract fixture writer, used to reach load/corruption assertions
// even while the candidate saver is a red-gate stub. This is test-only packing.
inline void fixture(Rig& r){
    auto patch=std::make_unique<state::PatchState>(r.before);patch->media={};patch->media.kind=state::ReferenceKind::PortablePayload;patch->media.location.set("/MMUCS_PORTABLE_SELF");patch->media.playable=patch->sample;patch->media.storage=r.before.media.storage;
    patch->media.payloadOffset=1;patch->media.payloadBytes=patch->sample.frames*8;auto manifest=encoded(*patch);patch->media.payloadOffset=92+manifest.size();manifest=encoded(*patch);
    auto wave=read(r.original);std::vector<std::byte> payload(patch->media.payloadBytes);for(unsigned c=0;c<2;++c)for(unsigned f=0;f<patch->sample.frames;++f)put(payload,(c*patch->sample.frames+f)*4,little(wave,44+(f*2+c)*4,4),4);
    std::vector<std::byte> manifestBytes(manifest.size());std::copy_n(reinterpret_cast<const std::byte*>(manifest.data()),manifest.size(),manifestBytes.begin());auto m=source(manifestBytes),p=source(payload);auto mh=state::hashFile(m),ph=state::hashFile(p);REQUIRE(mh.status && ph.status);
    std::vector<std::byte> file(92+manifest.size()+payload.size());std::string_view magic="MMUCPRE1";for(unsigned i=0;i<8;++i)file[i]=std::byte(magic[i]);put(file,8,1,4);put(file,12,manifest.size(),8);put(file,20,payload.size(),8);
    for(unsigned i=0;i<32;++i){file[28+i]=std::byte(mh.digest[i]);file[60+i]=std::byte(ph.digest[i]);}std::copy(manifestBytes.begin(),manifestBytes.end(),file.begin()+92);std::copy(payload.begin(),payload.end(),file.begin()+92+manifest.size());write(r.destination,file);
}
inline std::unique_ptr<state::PatchState> load(const fs::path& file,sample::Generation* generation=nullptr){
    plugin::InstanceServices assets(96*MiB);REQUIRE(assets.bindWorker());auto initial=std::make_unique<state::PatchState>();control::MarblesEngine engine;engine.init(1);initial->working.engine=coreArchive(engine);initial->working.initialRestart=initial->working.engine;state::StateCoordinator coordinator(*initial);state::PortablePreset preset(assets,coordinator);auto result=preset.load(file.string());REQUIRE(result && result.generation);if(generation)*generation=result.generation;
    auto patch=std::make_unique<state::PatchState>();REQUIRE(coordinator.saveValues(*patch));REQUIRE(assets.acquireLease(result.generation));auto* asset=assets.borrowLeased(result.generation);REQUIRE(asset && asset->identity==patch->sample);REQUIRE(assets.releaseLease(result.generation));REQUIRE(assets.discardAfterQuiescence());return patch;
}
}
}
