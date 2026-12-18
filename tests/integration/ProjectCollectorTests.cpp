// SPDX-License-Identifier: AGPL-3.0-only
#include "StateFixture.h"
#include "state/ProjectCollector.h"
#include "state/MediaIdentity.h"
#include "sample/ImportService.h"
#include <bit>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <functional>
#include <thread>
#include "AssetFixture.h"
#include <sys/stat.h>
#include <unistd.h>
using namespace marbls;namespace fs=std::filesystem;
namespace {
std::vector<std::byte> bytes(const fs::path& path){std::ifstream in(path,std::ios::binary);REQUIRE(in);std::vector<std::byte> b(fs::file_size(path));in.read(reinterpret_cast<char*>(b.data()),b.size());REQUIRE(in);return b;}
sample::ByteSource source(std::vector<std::byte>& b){return {&b,b.size(),[](void* p,std::uint64_t at,std::span<std::byte> out)noexcept{auto& v=*static_cast<std::vector<std::byte>*>(p);std::copy_n(v.begin()+at,out.size(),out.begin());return true;}};}
void write(const fs::path& path,std::string_view text){std::ofstream out(path,std::ios::binary);out<<text;out.close();REQUIRE(out);}
std::string hex(const state::Digest& digest){std::string s;for(auto b:digest){s+="0123456789abcdef"[b>>4];s+="0123456789abcdef"[b&15];}return s;}
struct Rig {
    fs::path owned,root,file;
    state::PatchState before=test::savedPatch();
    plugin::InstanceServices assets{96ull*1024*1024};
    std::unique_ptr<state::StateCoordinator> coordinator;
    sample::Generation generation;
    std::function<int(state::CollectionStage,std::string_view,std::uint64_t)> action;
    bool cancel=false;
    std::array<unsigned,8> visited{};
    explicit Rig(bool floating=false){
        char name[]="/tmp/marbls-collection-XXXXXX";auto* p=::mkdtemp(name);REQUIRE(p);owned=p;root=owned/"project";fs::create_directory(root);file=owned/"source.audio";
        std::ofstream out(file,std::ios::binary);auto n=[&](std::uint32_t v,unsigned size){for(unsigned i=0;i<size;++i)out.put(char(v>>(8*i)));};
        constexpr unsigned frames=32768,data=frames*8;
        out.write("RIFF",4);n(36+data,4);out.write("WAVEfmt ",8);n(16,4);n(floating?3:1,2);n(2,2);n(48000,4);n(384000,4);n(8,2);n(32,2);out.write("data",4);n(data,4);
        for(unsigned f=0;f<frames;++f){n(floating?std::bit_cast<std::uint32_t>(float(f%17)/8.f):0x12345679+f,4);n(floating?std::bit_cast<std::uint32_t>(-float(f%13)/8.f):0xfedcba99-f,4);}out.close();REQUIRE(out);
        auto b=bytes(file);auto s=source(b);auto decoded=sample::decodeAudio(s);REQUIRE(decoded.status && decoded.audio);auto identity=state::identifyAudio(*decoded.audio);REQUIRE(identity.status);
        auto hash=state::hashFile(s);REQUIRE(hash.status);before.sample=identity.identity;before.media.playable=before.sample;before.media.location.set(file.string());before.media.referencedFile=hash.digest;before.media.referencedBytes=b.size();
        before.media.storage=floating?state::Storage::Float32Pcm:state::Storage::Int32Pcm;
        before.provenance.originalFile=hash.digest;before.provenance.originalBytes=b.size();before.provenance.rawFrames=before.provenance.validFrames=frames;before.provenance.sanitized=0;
        before.region={3,frames-1};REQUIRE(state::equalSlices(before.sample,before.region,7,before.slices));before.captured.sample=before.sample;before.captured.region=before.region;before.captured.slices=before.slices;
        REQUIRE(state::validPatchValues(before));coordinator=std::make_unique<state::StateCoordinator>(before);REQUIRE(assets.bindWorker());
        struct Build {state::PatchState& patch;sample::DecodedAudio& audio;} context{before,*decoded.audio};
        auto prepared=assets.prepare(data,data+4096,[](void* p)->std::unique_ptr<const sample::SampleAsset>{auto& b=*static_cast<Build*>(p);return std::make_unique<const sample::SampleAsset>(b.patch.sample,b.patch.provenance,std::move(b.audio.pcm));},&context);
        REQUIRE(prepared && assets.activate(*prepared));generation=*prepared;
    }
    ~Rig(){assets.discardAfterQuiescence();std::error_code ignored;fs::remove_all(owned,ignored);}
    state::CollectionResult collect(std::string_view selected={}){
        state::CollectionOptions o{this,[](void* p,state::CollectionStage stage,std::string_view path,std::uint64_t units){auto& r=*static_cast<Rig*>(p);++r.visited[unsigned(stage)];return r.action?r.action(stage,path,units):0;},[](void* p){return static_cast<Rig*>(p)->cancel;}};
        state::ProjectCollector collector(assets,*coordinator,o);return collector.collect(selected.empty()?root.string():selected,generation);
    }
    state::PatchState saved(){state::PatchState p;REQUIRE(coordinator->saveValues(p));return p;}
    fs::path destination()const{return root/"Samples/MARBLS"/(hex(before.sample.audio)+".wav");}
    void unchanged(){REQUIRE(saved()==before);REQUIRE(assets.assetCount()==1);}
    void noTemps(){if(fs::exists(root/"Samples/MARBLS"))for(const auto& e:fs::directory_iterator(root/"Samples/MARBLS"))REQUIRE(e.path().filename().string().find(".tmp-")!=0);}
    void content(const fs::path& path){auto b=bytes(path);auto s=source(b);auto decoded=sample::decodeAudio(s);REQUIRE(decoded.status && decoded.audio);auto id=state::identifyAudio(*decoded.audio);REQUIRE(id.status && id.identity==before.sample);auto current=saved();REQUIRE(current.provenance==before.provenance && current.captured==before.captured && current.region==before.region && current.controls==before.controls);}
};
}
int main(){int failures=0;
    failures+=test::run("new collections use MARBLS",[]{
        Rig r;
        REQUIRE(r.collect());
        REQUIRE(r.saved().media.location.view().starts_with("Samples/MARBLS/"));
    });
    failures+=test::run("restore honors the saved legacy folder even with a current collection",[]{
        Rig r;
        REQUIRE(r.collect());
        auto patch=r.saved();
        const auto name=r.destination().filename();
        const auto legacy=r.root/"Samples/MalevolentMucs"/name;
        fs::create_directories(legacy.parent_path());
        fs::rename(r.destination(),legacy);
        write(r.destination(),"wrong recording");
        patch.media.location.set(fs::relative(legacy,r.root).string());
        auto restore=[&](sample::MediaAvailability expected){
            plugin::InstanceServices assets(96ull*1024*1024);
            state::StateCoordinator coordinator(r.before);
            sample::ImportService importer(assets,coordinator);
            REQUIRE(importer.requestRestoration(patch,importer.clockNow()));
            REQUIRE(importer.work());
            REQUIRE(importer.telemetry().availability==expected);
            state::PatchState after;
            REQUIRE(coordinator.saveValues(after) && after==patch);
            REQUIRE(assets.discardAfterQuiescence());
        };
        restore(sample::MediaAvailability::Playable);
        fs::remove(legacy);
        fs::copy_file(r.file,r.destination(),fs::copy_options::overwrite_existing);
        restore(sample::MediaAvailability::Missing);
        fs::create_symlink(r.file,legacy);
        restore(sample::MediaAvailability::Missing);
    });
    failures+=test::run("root must be explicitly selected and existing",[]{Rig r;state::ProjectCollector collector(r.assets,*r.coordinator);
        for(auto root:{std::string{},std::string{"relative"},(r.owned/"absent").string()}){auto result=collector.collect(root,r.generation);REQUIRE(result.error==state::CollectionError::InvalidRoot);r.unchanged();}REQUIRE(fs::is_empty(r.root));});
    failures+=test::run("exact source bytes and project-relative reference publish durably",[]{Rig r;auto original=bytes(r.file);auto result=r.collect();REQUIRE(result && result.published && !result.reused && result.fileSynced && result.directorySynced);REQUIRE(fs::equivalent(result.path,r.destination()));
        auto p=r.saved();REQUIRE(p.media.kind==state::ReferenceKind::ProjectRelative && p.media.rootHint.view()==fs::canonical(r.root).string() && p.media.location.view()==fs::relative(result.path,r.root).string());REQUIRE(bytes(result.path)==original && bytes(r.file)==original);r.content(result.path);r.noTemps();});
    for(bool floating:{false,true})for(bool changed:{false,true})failures+=test::run("typed loaded PCM fallback "+std::to_string(floating)+" changed="+std::to_string(changed),[&]{Rig r(floating);if(changed)write(r.file,"changed source must remain untouched");else fs::remove(r.file);auto result=r.collect();REQUIRE(result);r.content(result.path);REQUIRE(r.saved().media.storage==r.before.media.storage);if(changed)REQUIRE(bytes(r.file).size()==36);r.noTemps();});
    failures+=test::run("collection without matching playable memory requires relink",[]{Rig r;state::ProjectCollector c(r.assets,*r.coordinator);REQUIRE(c.collect(r.root.string(),{}).error==state::CollectionError::NoSample);r.unchanged();REQUIRE(fs::is_empty(r.root));});
    for(bool child:{false,true})failures+=test::run("no-follow containment rejects redirected project directories "+std::to_string(child),[&]{Rig r;auto outside=r.owned/"outside";fs::create_directory(outside);if(child){fs::create_directory(r.root/"Samples");fs::create_directory_symlink(outside,r.root/"Samples/MARBLS");}else fs::create_directory_symlink(outside,r.root/"Samples");REQUIRE(r.collect().error==state::CollectionError::Containment);REQUIRE(fs::is_empty(outside));r.unchanged();});
    failures+=test::run("verified same-file reuse preserves inode and different bytes get a suffix",[]{Rig r;fs::create_directories(r.destination().parent_path());fs::copy_file(r.file,r.destination());struct stat before{},after{};REQUIRE(::stat(r.destination().c_str(),&before)==0);auto result=r.collect();REQUIRE(result && result.reused && !result.published);REQUIRE(::stat(result.path.c_str(),&after)==0 && before.st_ino==after.st_ino);r.content(result.path);
        Rig collision;fs::create_directories(collision.destination().parent_path());write(collision.destination(),"unrelated");auto conflict=collision.collect();REQUIRE(conflict && conflict.path!=collision.destination() && fs::path(conflict.path).filename().string().ends_with("-1.wav"));REQUIRE(bytes(collision.destination()).size()==9);collision.content(conflict.path);});
    failures+=test::run("publication race never replaces a new destination",[]{Rig r;bool collided=false;r.action=[&](auto stage,auto path,auto){if(stage==state::CollectionStage::Publish && !collided){write(fs::path(path),"racing owner");collided=true;}return 0;};auto result=r.collect();REQUIRE(collided && result && result.path!=r.destination());REQUIRE(bytes(r.destination()).size()==12);r.content(result.path);});
    for(auto stage:{state::CollectionStage::Create,state::CollectionStage::Write,state::CollectionStage::Verify,state::CollectionStage::FileSync,state::CollectionStage::Publish,state::CollectionStage::DirectorySync,state::CollectionStage::ReferenceCommit})failures+=test::run("transaction failure retains reference at stage "+std::to_string(unsigned(stage)),[&]{Rig r;r.action=[&](auto current,auto,auto){return current==stage?EIO:0;};auto result=r.collect();REQUIRE(r.visited[unsigned(stage)] && !result && result.systemError==EIO);r.unchanged();r.noTemps();const bool orphan=stage==state::CollectionStage::DirectorySync || stage==state::CollectionStage::ReferenceCommit;REQUIRE(result.published==orphan);if(orphan){REQUIRE(fs::exists(result.path));r.content(result.path);}});
    failures+=test::run("disk-full at partial write cleans only the operation temporary",[]{Rig r;r.action=[](auto stage,auto,auto units){return stage==state::CollectionStage::Write && units?ENOSPC:0;};auto result=r.collect();REQUIRE(!result && result.systemError==ENOSPC);r.unchanged();r.noTemps();});
    failures+=test::run("cancellation during writing retains the previous patch",[]{Rig r;r.action=[&](auto stage,auto,auto units){if(stage==state::CollectionStage::Write && units)r.cancel=true;return 0;};REQUIRE(r.collect().error==state::CollectionError::Cancelled);r.unchanged();r.noTemps();});
    failures+=test::run("source mutation during copying cannot publish stale identity",[]{Rig r;bool changed=false;r.action=[&](auto stage,auto,auto units){if(stage==state::CollectionStage::Write && units && !changed){std::fstream out(r.file,std::ios::in|std::ios::out|std::ios::binary);out.seekp(48);out.put('z');out.flush();changed=true;}return 0;};REQUIRE(r.collect().error==state::CollectionError::ChangedSource && changed);r.unchanged();r.noTemps();});
    failures+=test::run("directory replacement after creation cannot redirect writes",[]{Rig r;bool replaced=false;auto outside=r.owned/"outside";fs::create_directory(outside);r.action=[&](auto stage,auto,auto){if(stage==state::CollectionStage::Write && !replaced){fs::rename(r.root/"Samples",r.root/"former");fs::create_directory_symlink(outside,r.root/"Samples");replaced=true;}return 0;};REQUIRE(r.collect().error==state::CollectionError::Containment && replaced);REQUIRE(fs::is_empty(outside));r.unchanged();for(auto& e:fs::directory_iterator(r.root/"former/MARBLS"))REQUIRE(e.path().filename().string().find(".tmp-")!=0);});
    failures+=test::run("busy reference journal leaves a durable unreferenced file",[]{Rig r;while(r.coordinator->edit(0x100,12).status==state::AcceptStatus::Accepted){}r.before=r.saved();auto result=r.collect();REQUIRE(result.error==state::CollectionError::Busy && result.published && result.directorySynced && !result.referenceCommitted);r.unchanged();REQUIRE(fs::exists(result.path));});
    failures+=test::run("sample lease survives retirement and prevents a third generation",[]{Rig r;r.action=[&](auto stage,auto,auto){if(stage==state::CollectionStage::Create){REQUIRE(r.assets.retire(r.generation));REQUIRE(r.assets.acknowledgeRetired(r.generation));REQUIRE(r.assets.reclaim()==0);REQUIRE(r.assets.prepare(4,4096,test::smallAsset,nullptr));REQUIRE(!r.assets.prepare(4,4096,test::smallAsset,nullptr));REQUIRE(r.assets.assetCount()==2);}return 0;};auto result=r.collect();REQUIRE(result);r.content(result.path);REQUIRE(r.assets.reclaim()==1);});
    failures+=test::run("folder relink verifies file hash and playable identity after a project move",[]{Rig r;fs::create_directories(r.destination().parent_path());fs::copy_file(r.file,r.destination());auto patch=r.before;patch.media.kind=state::ReferenceKind::ProjectRelative;patch.media.rootHint.set(r.root.string());patch.media.location.set(fs::relative(r.destination(),r.root).string());auto moved=r.owned/"moved";fs::rename(r.root,moved);fs::remove(r.file);
        plugin::InstanceServices assets(96ull*1024*1024);state::StateCoordinator coordinator(patch);sample::ImportService importer(assets,coordinator);REQUIRE(importer.requestProjectFolder(moved.string()));REQUIRE(importer.work());REQUIRE(importer.telemetry().stage==sample::ImportStage::Ready);state::PatchState after;REQUIRE(coordinator.saveValues(after));REQUIRE(after.media.kind==state::ReferenceKind::ProjectRelative && after.media.rootHint.view()==fs::canonical(moved).string() && after.media.location==patch.media.location && after.captured==patch.captured);REQUIRE(assets.discardAfterQuiescence());
        for(bool wrongIdentity:{false,true}){auto wrong=patch;if(wrongIdentity){wrong.sample.audio[0]^=1;wrong.media.playable=wrong.sample;wrong.captured.sample=wrong.sample;}else wrong.media.referencedFile[0]^=1;
            plugin::InstanceServices a(96ull*1024*1024);state::StateCoordinator c(wrong);sample::ImportService i(a,c);REQUIRE(i.requestProjectFolder(moved.string()));REQUIRE(i.work());REQUIRE(i.telemetry().stage==sample::ImportStage::Failed);state::PatchState retained;REQUIRE(c.saveValues(retained) && retained==wrong);REQUIRE(a.discardAfterQuiescence());}
    });
    failures+=test::run("recollecting a verified project file is an idempotent reference operation",[]{Rig r;auto first=r.collect();REQUIRE(first);auto before=r.saved();auto second=r.collect();REQUIRE(second && second.reused && !second.published && r.saved()==before);});
    failures+=test::run("reference commit preserves concurrent controls and a pending Capture prefix",[]{Rig r;REQUIRE(r.coordinator->captureIntent().status==state::AcceptStatus::Accepted);auto prefix=r.saved().replay;r.action=[&](auto stage,auto,auto){if(stage==state::CollectionStage::ReferenceCommit)REQUIRE(r.coordinator->edit(0x100,-12).status==state::AcceptStatus::Accepted);return 0;};auto result=r.collect();REQUIRE(result);auto after=r.saved();REQUIRE(after.replay==prefix && after.captured==r.before.captured && after.controls!=r.before.controls && after.pendingIntents[after.pendingIntentCount-1].folded);});
    failures+=test::run("concurrent reference change prevents stale collection commit",[]{Rig r;state::MediaReference replacement=r.before.media;replacement.location.set((r.owned/"new-reference.wav").string());r.action=[&](auto stage,auto,auto){if(stage==state::CollectionStage::ReferenceCommit)REQUIRE(r.coordinator->updateReference(r.before.sample,r.before.media,replacement).status==state::AcceptStatus::Accepted);return 0;};auto result=r.collect();REQUIRE(!result && result.published && result.directorySynced && r.saved().media==replacement);});
    failures+=test::run("temporary path substitution never deletes a foreign replacement",[]{Rig r;fs::path foreign;r.action=[&](auto stage,auto path,auto){if(stage==state::CollectionStage::Write && foreign.empty()){foreign=path;fs::rename(foreign,r.owned/"displaced-owned-temp");write(foreign,"foreign replacement");}return 0;};auto result=r.collect();REQUIRE(!result && result.error==state::CollectionError::Verify && bytes(foreign).size()==19);r.unchanged();});
    failures+=test::run("changed destination after publication is retained but never referenced",[]{Rig r;r.action=[](auto stage,auto path,auto){if(stage==state::CollectionStage::ReferenceCommit)write(fs::path(path),"foreign destination");return 0;};auto result=r.collect();REQUIRE(!result && result.published && result.error==state::CollectionError::Verify && bytes(result.path).size()==19);r.unchanged();});
    failures+=test::run("saved project reference restores through its verified root hint",[]{Rig r;auto collected=r.collect();REQUIRE(collected);auto patch=r.saved();fs::remove(r.file);
        plugin::InstanceServices assets(96ull*1024*1024);state::StateCoordinator coordinator(r.before);sample::ImportService importer(assets,coordinator);REQUIRE(importer.requestRestoration(patch,importer.clockNow()));REQUIRE(importer.work());REQUIRE(importer.telemetry().stage==sample::ImportStage::Ready && importer.telemetry().availability==sample::MediaAvailability::Playable);state::PatchState after;REQUIRE(coordinator.saveValues(after) && after==patch);REQUIRE(assets.discardAfterQuiescence());
    });
    for(bool changed:{false,true})failures+=test::run("missing or changed project hint restores the saved silent patch "+std::to_string(changed),[&]{Rig r;auto collected=r.collect();REQUIRE(collected);auto patch=r.saved();if(changed)write(collected.path,"changed");else fs::rename(r.root,r.owned/"moved");
        plugin::InstanceServices assets(96ull*1024*1024);state::StateCoordinator coordinator(r.before);sample::ImportService importer(assets,coordinator);REQUIRE(importer.requestRestoration(patch,importer.clockNow()));REQUIRE(importer.work());REQUIRE(importer.telemetry().stage==sample::ImportStage::Ready && importer.telemetry().availability==(changed?sample::MediaAvailability::Changed:sample::MediaAvailability::Missing));state::PatchState after;REQUIRE(coordinator.saveValues(after) && after==patch);REQUIRE(assets.assetCount()==0 && assets.discardAfterQuiescence());
    });
    failures+=test::run("collection completes on the default macOS worker stack",[]{std::exception_ptr failure;std::jthread worker([&]{try{auto r=std::make_unique<Rig>();auto result=r->collect();REQUIRE(result);r->content(result.path);}catch(...){failure=std::current_exception();}});worker.join();if(failure)std::rethrow_exception(failure);});
    failures+=test::run("folder relink rejects symlink files and parent traversal without touching state",[]{Rig r;auto patch=r.before;patch.media.kind=state::ReferenceKind::ProjectRelative;patch.media.rootHint.set(r.root.string());patch.media.location.set("Samples/MARBLS/link.wav");fs::create_directories(r.root/"Samples/MARBLS");fs::create_symlink(r.file,r.root/"Samples/MARBLS/link.wav");
        plugin::InstanceServices assets(96ull*1024*1024);state::StateCoordinator c(patch);sample::ImportService i(assets,c);REQUIRE(i.requestProjectFolder(r.root.string()));REQUIRE(i.work());REQUIRE(i.telemetry().stage==sample::ImportStage::Failed);state::PatchState current;REQUIRE(c.saveValues(current) && current==patch);REQUIRE(assets.discardAfterQuiescence());
        auto good=patch;patch.media.location.set("Samples/MARBLS/../../../source.audio");state::StateCoordinator invalid(good);sample::ImportService bad(assets,invalid);REQUIRE(bad.requestRestoration(patch,bad.clockNow()));REQUIRE(bad.work() && bad.telemetry().stage==sample::ImportStage::Failed);REQUIRE(invalid.saveValues(current) && current==good);
    });
    return failures?1:0;
}
