// SPDX-License-Identifier: AGPL-3.0-only
#include "StateFixture.h"
#include "dsp/SincReader.h"
#include "sample/ImportService.h"
#include "state/PresetBank.h"
#include "state/PortablePreset.h"
#include <cerrno>
#include "state/LibraryPath.h"
#include <filesystem>
#include <fstream>
#include <cmath>
#include <chrono>

using namespace marbls;
namespace fs=std::filesystem;
namespace {
std::string utf8(const fs::path& path) {
    auto value=path.u8string();
    return {reinterpret_cast<const char*>(value.data()),value.size()};
}
struct Folder {
    fs::path root=fs::temp_directory_path()/("marbls-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Folder() { REQUIRE(fs::create_directory(root)); }
    ~Folder() { std::error_code ignored; fs::remove_all(root,ignored); }
};
std::string library;
std::string selectedProject;
struct Instance {
    plugin::InstanceServices assets{96ull*1024*1024};
    state::StateCoordinator coordinator;
    sample::ImportService importer{assets,coordinator,{.libraryRoot=[] {return library;},
        .projectRoot=[] {return selectedProject;}}};
    explicit Instance(const state::PatchState& patch):coordinator(patch) { REQUIRE(assets.bindWorker()); }
    ~Instance() { assets.discardAfterQuiescence(); }
    state::PatchState saved() {
        state::PatchState value;
        REQUIRE(coordinator.saveValues(value));
        return value;
    }
    void ready() {
        REQUIRE(importer.work());
        auto progress=importer.telemetry();
        if(progress.stage!=sample::ImportStage::Ready)std::cerr<<progress.status.message<<"\n";
        REQUIRE(progress.stage==sample::ImportStage::Ready);
    }
};
}
int main(int argc,char** argv) {
    if(argc==1 && test::run("library references survive relocation without trusting names",[]{
        Folder folder;
        folder.root=fs::canonical(folder.root);
        auto old=folder.root/"Old";
        auto moved=folder.root/fs::path(u8"音楽");
        auto relative=fs::path("Samples")/"Nested"/"beat.wav";
        REQUIRE(fs::create_directories(old/relative.parent_path()));
        auto demo=state::demoAudio(state::Demo::Drums);
        std::ofstream(old/relative,std::ios::binary).write(demo.data(),demo.size());
        library=utf8(old);
        auto initial=test::savedPatch();
        initial.working.bridge={};
        auto first=std::make_unique<Instance>(initial);
        REQUIRE(first->importer.request(utf8(old/relative)));
        first->ready();
        auto original=first->saved();
        REQUIRE(original.media.rootHint.view()==library);
        REQUIRE(first->assets.activate(first->importer.telemetry().generation));
        REQUIRE(first->importer.requestMedia(sample::MediaOperation::SavePortable,utf8(old/"Beat.marbls")));
        first->ready();
        auto reader=std::make_unique<Instance>(test::savedPatch());
        REQUIRE(reader->importer.requestMedia(sample::MediaOperation::LoadPortable,utf8(old/"Beat.marbls")));
        reader->ready();
        auto preset=reader->saved();
        REQUIRE(preset.media.rootHint.view()==library);
        fs::rename(old,moved);
        auto recall=[](const state::PatchState& saved,sample::MediaAvailability availability){
            state::PatchState decoded;
            REQUIRE(state::decodeState(test::encoded(saved),decoded)==state::StateError::None);
            auto other=std::make_unique<Instance>(decoded);
            REQUIRE(other->importer.requestRestoration(decoded,other->importer.clockNow()));
            other->ready();
            REQUIRE(other->importer.telemetry().availability==availability);
            return other->saved();
        };
        using Availability=sample::MediaAvailability;
        library.clear();
        REQUIRE(recall(original,Availability::Missing).media==original.media);
        library=utf8(moved);
        auto loaded=recall(preset,Availability::Playable);
        REQUIRE(loaded.media.rootHint.view()==library && loaded.sample==preset.sample);
        original.media.rootHint={};
        original.media.location={};
#ifdef _WIN32
        REQUIRE(original.media.rootHint.set("/Volumes/Music/Library"));
        REQUIRE(original.media.location.set("/Volumes/Music/Library/Samples/Nested/beat.wav"));
#else
        REQUIRE(original.media.rootHint.set("D:\\Library"));
        REQUIRE(original.media.location.set("D:\\Library\\Samples\\Nested\\beat.wav"));
#endif
        auto result=recall(original,Availability::Playable);
        REQUIRE(result.media.rootHint.view()==library);
        REQUIRE(result.controls==original.controls && result.sample==original.sample);
        REQUIRE(result.media.referencedFile==original.media.referencedFile);
        REQUIRE(state::librarySuffix("/Music","/Music2/file.wav").empty());
        REQUIRE(state::librarySuffix("/Music","/Music/../file.wav").empty());
        REQUIRE(state::librarySuffix("/Music","/Music/a//b").empty());
        REQUIRE(state::librarySuffix("/Music","/Music/a\\b").empty());
#ifndef _WIN32
        fs::rename(moved/"Samples",folder.root/"outside");
        fs::create_directory_symlink(folder.root/"outside",moved/"Samples");
        REQUIRE(recall(original,Availability::Missing).media==original.media);
        fs::remove(moved/"Samples");
        fs::rename(folder.root/"outside",moved/"Samples");
#endif
        std::ofstream(moved/relative,std::ios::binary|std::ios::trunc)<<"different";
        REQUIRE(recall(original,Availability::Changed).media==original.media);
        library.clear();
    }))return 1;
    return test::run("collect playable PCM, move across roots, verify recovery and reject corruption",[&] {
        Folder folder;
        auto project=folder.root/"Original";
        REQUIRE(fs::create_directory(project));
        auto audio=folder.root/fs::path(u8"音楽 sample.wav");
        if(argc==2)fs::copy_file(argv[1],audio);
        else {
            std::ofstream out(audio,std::ios::binary);
            auto demo=state::demoAudio(state::Demo::Drums);
            out.write(demo.data(),demo.size());
            REQUIRE(out.good());
        }
        auto first=std::make_unique<Instance>(test::savedPatch());
        REQUIRE(first->importer.request(utf8(audio)));
        first->ready();
        auto generation=first->importer.telemetry().generation;
        REQUIRE(first->assets.activate(generation));
        auto before=first->saved();
        REQUIRE(first->importer.requestMedia(sample::MediaOperation::Collect,utf8(project)));
        first->ready();
        auto saved=first->saved();
        REQUIRE(saved.media.kind==state::ReferenceKind::ProjectRelative);
        const bool aiff=before.provenance.container.view()=="AIFF/AIFF-C";
        REQUIRE(saved.media.location.view().ends_with(aiff?".aiff":".wav"));
        if(aiff)REQUIRE(saved.media.referencedFile==before.media.referencedFile);
        REQUIRE(saved.sample==before.sample && saved.provenance==before.provenance);
        REQUIRE(saved.controls==before.controls && saved.captured==before.captured);
        // Exercise the same worker publication and confirmed replacement paths
        // on both platforms using only owned fixture files.
        auto preset=utf8(folder.root/fs::path(u8"移動.marbls"));
        REQUIRE(first->importer.requestMedia(sample::MediaOperation::SavePortable,preset));
        first->ready();
        auto confirmation=first->importer.requestMedia(sample::MediaOperation::SavePortable,preset);
        REQUIRE(confirmation && first->importer.work());
        REQUIRE(first->importer.telemetry().stage==sample::ImportStage::AwaitingOverwrite);
        REQUIRE(first->importer.confirmOverwrite(confirmation,true));
        first->ready();
        REQUIRE(!first->importer.telemetry().cleanupError);
        // Force rollback after replacing a complete preset with settings only.
        auto prior=state::inspectPresetDestination(preset);
        REQUIRE(prior);
        state::PresetOptions fault;
        fault.checkpoint=[](void*,state::PresetStage stage,std::string_view,std::uint64_t){
            return stage==state::PresetStage::Commit?EIO:0;
        };
        state::PortablePreset writer(first->assets,first->coordinator,fault);
        auto failed=writer.save(preset,generation,prior,state::PresetContent::Settings);
        REQUIRE(failed.published && !failed.committed && failed.error==state::PresetError::IO);
        REQUIRE(failed.retainedBackup.empty());
        auto recovered=state::inspectPresetDestination(preset);
        REQUIRE(recovered && recovered->inode==prior->inode && recovered->hash==prior->hash);
        REQUIRE(fs::remove(audio));
        auto moved=folder.root/fs::path(u8"移動 Project");
        fs::rename(project,moved);
#ifdef _WIN32
        REQUIRE(saved.media.rootHint.set("/Volumes/Old/Session"));
#else
        REQUIRE(saved.media.rootHint.set("D:/Old/Session"));
#endif
        state::PatchState patch;
        REQUIRE(state::decodeState(test::encoded(saved),patch)==state::StateError::None);
        auto second=std::make_unique<Instance>(patch);
        REQUIRE(second->importer.requestRestoration(patch,second->importer.clockNow()));
        second->ready();
        REQUIRE(second->importer.telemetry().availability==sample::MediaAvailability::Missing);
        selectedProject=utf8(moved);
        auto restoreSelected=[&](sample::MediaAvailability expected){
            auto instance=std::make_unique<Instance>(patch);
            REQUIRE(instance->importer.requestRestoration(patch,instance->importer.clockNow()));
            instance->ready();
            REQUIRE(instance->importer.telemetry().availability==expected);
            return instance->saved();
        };
        auto mapped=restoreSelected(sample::MediaAvailability::Playable);
        REQUIRE(mapped.media.rootHint!=patch.media.rootHint);
        mapped.media.rootHint=patch.media.rootHint;
        REQUIRE(mapped==patch);
        REQUIRE(second->importer.requestProjectFolder(utf8(moved)));
        second->ready();
        auto after=second->saved();
        REQUIRE(second->importer.telemetry().resultPath==after.media.rootHint);
        REQUIRE(after.media.location==patch.media.location && after.media.rootHint!=patch.media.rootHint);
        REQUIRE(after.sample==before.sample && after.controls==before.controls && after.captured==before.captured);
        auto other=second->importer.telemetry().generation;
        REQUIRE(second->assets.activate(other));
        dsp::SincReader original,restored;
        REQUIRE(original.prepare(*first->assets.borrow(generation),0,before.sample.frames,true,48000,3.5));
        REQUIRE(restored.prepare(*second->assets.borrow(other),0,after.sample.frames,true,48000,3.5));
        REQUIRE(original.span().outputFrames==restored.span().outputFrames);
        for(std::uint64_t i=0;i<original.span().outputFrames;i+=4) {
            auto block=restored.readFour(i);
            for(unsigned n=0;n<4;++n) {
                auto expected=original.read(i+n);
                for(unsigned c=0;c<2;++c)REQUIRE(std::abs(expected[c]-block[n][c])<=1e-5);
            }
        }
        std::ofstream(moved/fs::path(saved.media.location.view()),std::ios::binary|std::ios::trunc)<<"wrong";
        REQUIRE(restoreSelected(sample::MediaAvailability::Changed)==patch);
        auto third=std::make_unique<Instance>(patch);
        REQUIRE(third->importer.requestProjectFolder(utf8(moved)));
        REQUIRE(third->importer.work() && third->importer.telemetry().stage==sample::ImportStage::Failed);
        REQUIRE(third->saved()==patch);
    });
}
