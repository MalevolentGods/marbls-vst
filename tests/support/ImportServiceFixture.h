// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ImportFixture.h"
#include "StateFixture.h"
#include "sample/ImportService.h"
#include <filesystem>
#include <functional>
#include <fstream>
#include <thread>
namespace marbls::test {
inline std::string fixturePath(std::string_view id){
    for(auto& f:importFixtures)if(f.id==id)return std::string(MARBLS_FIXTURE_ROOT)+"/"+f.file;
    throw std::runtime_error("Missing fixture ID");
}
struct ImportRig {
    static constexpr std::uint64_t MiB=1024*1024;
    state::PatchState before=savedPatch();
    plugin::InstanceServices assets{96*MiB};
    state::StateCoordinator coordinator{before};
    std::uint64_t now=1000000000;
    std::function<void(sample::ImportStage,std::uint64_t,std::uint64_t)> action;
    std::optional<sample::ImportAllocation> failAllocation;
    std::array<unsigned,15> visits{};
    sample::Generation active;
    std::unique_ptr<sample::ImportService> importer;
    std::filesystem::path owned;
    explicit ImportRig(sample::ImportOptions options={}){
        REQUIRE(assets.bindWorker());
        auto builder=[](void* p)->std::unique_ptr<const sample::SampleAsset>{
            auto& patch=*static_cast<state::PatchState*>(p);sample::IntegerPlanes pcm;
            pcm[0].resize(patch.sample.frames);pcm[1].resize(patch.sample.frames);
            return std::make_unique<const sample::SampleAsset>(patch.sample,patch.provenance,std::move(pcm));
        };
        auto handle=assets.prepare(768000,MiB,builder,&before);REQUIRE(handle && assets.activate(*handle));active=*handle;
        options.hooks={this,
            [](void* p) noexcept{return static_cast<ImportRig*>(p)->now;},
            [](void* p,sample::ImportStage stage,std::uint64_t id,std::uint64_t units) noexcept{
                auto& r=*static_cast<ImportRig*>(p);++r.visits[unsigned(stage)];if(r.action)r.action(stage,id,units);
            },[](void* p,sample::ImportAllocation kind,std::uint64_t) noexcept{return static_cast<ImportRig*>(p)->failAllocation!=kind;}};
        importer=std::make_unique<sample::ImportService>(assets,coordinator,options);
        std::array<char,64> pattern{};std::string name="/tmp/marbls-import-XXXXXX";std::copy(name.begin(),name.end(),pattern.begin());
        auto* dir=::mkdtemp(pattern.data());REQUIRE(dir);owned=dir;
    }
    ~ImportRig(){
        auto pending=importer->telemetry().generation;importer.reset();
        if(pending && !assets.cancelReady(pending)){assets.retire(pending);assets.acknowledgeRetired(pending);}
        assets.retire(active);assets.acknowledgeRetired(active);assets.reclaim();
        std::error_code ignored;std::filesystem::remove_all(owned,ignored);
    }
    std::string copy(std::string_view id,const char* name="source.wav"){
        auto path=owned/name;std::filesystem::copy_file(fixturePath(id),path,std::filesystem::copy_options::overwrite_existing);return path.string();
    }
    void unchanged(){
        state::PatchState current;REQUIRE(coordinator.saveValues(current));REQUIRE(current==before);
        REQUIRE(assets.borrow(active));REQUIRE(assets.assetCount()==1);
    }
    sample::Generation apply(){
        auto t=importer->telemetry();REQUIRE(t.stage==sample::ImportStage::Ready && t.generation);
        state::AudioCommand command;REQUIRE(coordinator.takeAudioCommand(command));
        REQUIRE(command.command.kind==state::CommandKind::ReplaceAsset && command.command.target==t.generation && command.target);
        auto patch=*command.target;REQUIRE(patch.hasSample && !patch.captured.present && patch.sample==patch.media.playable);
        REQUIRE(patch.region.start==0 && patch.region.end==patch.sample.frames);
        REQUIRE(patch.slices.count==std::min<std::uint64_t>(16,patch.sample.frames));
        REQUIRE(assets.activate(t.generation));REQUIRE(assets.retire(active));
        REQUIRE(coordinator.releaseAudioCommand(command));patch.completedRevision=patch.acceptedRevision;
        patch.working.completedRevision=patch.completedRevision;patch.pendingIntentCount=0;
        REQUIRE(coordinator.publishCompleted(patch));REQUIRE(coordinator.refresh());
        return t.generation;
    }
};
}
