// SPDX-License-Identifier: AGPL-3.0-only
#include "ImportService.h"
#include "WaveformAnalysis.h"
#include "CodecMemory.h"
#include "state/MediaIdentity.h"
#include "state/LibraryPath.h"
#include "state/ProjectDirectory.h"
#include "state/PortablePreset.h"
#include "state/ProjectCollector.h"
#include <atomic>
#include <algorithm>
#include <cstring>
#include <chrono>
#include <limits>
#include <mutex>
#ifndef _WIN32
#include <sys/sysctl.h>
#endif
namespace marbls::sample {
namespace {
constexpr std::uint64_t MiB=1024*1024,maximumSource=2147483648ull;
std::uint64_t monotonic() noexcept {return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
bool libraryReference(const state::MediaReference& media) noexcept {
    return media.rootHint.size && (media.kind==state::ReferenceKind::ExternalFile ||
                                  media.kind==state::ReferenceKind::PortablePayload);
}
bool sameFile(const files::Info& a,const files::Info& b) noexcept {
    return a.st_dev==b.st_dev && a.st_ino==b.st_ino && a.st_size==b.st_size &&
        a.st_mtimespec.tv_sec==b.st_mtimespec.tv_sec && a.st_mtimespec.tv_nsec==b.st_mtimespec.tv_nsec &&
        a.st_ctimespec.tv_sec==b.st_ctimespec.tv_sec && a.st_ctimespec.tv_nsec==b.st_ctimespec.tv_nsec;
}
}
std::optional<std::uint64_t> playableBytes(std::uint64_t frames,unsigned channels) noexcept {
    if(!frames || !channels || channels>2 || frames>512*MiB/(4*channels))return {};
    return frames*channels*4;
}
ImportStatus validateImportSize(std::uint64_t bytes,std::uint64_t frames,unsigned rate,unsigned channels) noexcept {
    if(bytes>maximumSource)return {ImportError::SourceLimit,"Source file exceeds 2 GiB"};
    if(!rate || rate>192000 || !frames || !channels || channels>2)return {ImportError::Unsupported,"Invalid playable audio attributes"};
    if(frames>std::uint64_t(rate)*300)return {ImportError::DurationLimit,"Audio exceeds 300 seconds"};
    if(!playableBytes(frames,channels))return {ImportError::MemoryLimit,"Playable PCM exceeds 512 MiB"};return {};
}
struct ImportService::Impl {
    std::atomic<std::uint64_t> stateChanges{0};
    struct Request {std::uint64_t id{},accepted{};std::string path;std::unique_ptr<state::PatchState> restored;bool relink=false,automatic=false;state::SampleIdentity expected;state::SourceProvenance retainedProvenance;std::optional<state::MediaReference> projectMedia;std::string projectRoot;
        MediaOperation operation=MediaOperation::Replace;std::optional<state::PresetDestination> overwrite;};
    struct Job {
        Impl& owner;Request request;int descriptor=-1;files::Info initial{};
        ImportTelemetry progress;ImportStage phase=ImportStage::Queued;std::uint64_t units=0,checks=0;
        ImportStatus failure;Generation generation;bool timedOut=false,superseded=false;
        state::SampleIdentity identity;state::SourceProvenance provenance;state::MediaReference media;
        SamplePreview preview;
        std::optional<state::PresetSettings> settings;
        std::string_view embedded;
        bool keepSample=false;
        std::string mappedRoot;
        bool openProject(std::string_view root,std::string_view relative){
            project=std::make_unique<state::ProjectDirectory>();
            if(!project->open(root,false,relative))return false;
            request.path=project->root+"/"+std::string(relative);
            descriptor=project->openFile(relative);
            return descriptor>=0;
        }
        void rememberLibrary(state::MediaReference& reference) {
            if(!owner.options.libraryRoot)return;
            auto root=owner.options.libraryRoot();
            auto suffix=state::librarySuffix(root,std::string(reference.location.view()));
            if(!state::libraryCandidate(root,suffix).empty())reference.rootHint.set(root);
        }
        void resolveLibrary(const state::MediaReference& reference) {
            if(!owner.options.libraryRoot || !libraryReference(reference))return;
            files::Info info{};
            if(state::localAbsolutePath(request.path) &&
               (files::lstat(request.path.c_str(),&info)==0 || (errno!=ENOENT && errno!=ENOTDIR)))return;
            auto root=owner.options.libraryRoot();
            auto suffix=state::librarySuffix(std::string(reference.rootHint.view()),request.path);
            auto candidate=state::libraryCandidate(root,suffix);
            if(!candidate.empty()){
                request.path=std::move(candidate);
                mappedRoot=std::move(root);
            }
        }
        std::optional<state::SnapshotHandle> restoration;
        std::optional<state::FileDigestResult> original;
        std::unique_ptr<state::ProjectDirectory> project;
        std::unique_ptr<state::PortableReader> portable;
        bool referenceChecked=false,unavailable=false;
        explicit Job(Impl& service,Request r):owner(service),request(std::move(r)){progress.request=request.id;progress.operation=request.operation;}
        ~Job(){if(descriptor>=0)files::close(descriptor);}
        bool check() noexcept {
            const auto now=owner.now();progress.elapsedNanoseconds=now>=request.accepted?now-request.accepted:UINT64_MAX;
            if(owner.latest.load(std::memory_order_acquire)!=request.id){superseded=true;failure={ImportError::Cancelled,"A newer import superseded this request"};return false;}
            if(owner.cancelled.load(std::memory_order_acquire)==request.id){failure={ImportError::Cancelled,"Import cancelled"};return false;}
            if(progress.elapsedNanoseconds>=owner.options.timeoutNanoseconds){timedOut=true;failure={ImportError::Cancelled,"Import preparation exceeded its request deadline"};return false;}
            return bool(failure);
        }
        bool checkpoint(ImportStage stage,std::uint64_t amount=0) noexcept {
            if(phase!=stage){phase=stage;units=checks=0;}progress.stage=stage;
            if(owner.options.hooks.checkpoint)owner.options.hooks.checkpoint(owner.options.hooks.context,stage,request.id,amount);
            const bool keepGoing=check();owner.report(*this);return keepGoing;
        }
        bool stable() noexcept {
            if(!embedded.empty())return true;
            files::Info held{},named{};
            if(files::fstat(descriptor,&held)!=0 || files::status(request.path.c_str(),&named)!=0 || !sameFile(initial,held) || !sameFile(initial,named) || (project && !project->stable())){
                failure={ImportError::ChangedSource,"The source changed during import; the previous sample is retained"};return false;
            }return true;
        }
        bool allocation(ImportAllocation kind,std::uint64_t bytes) noexcept {
            if(owner.options.hooks.allowAllocation && !owner.options.hooks.allowAllocation(owner.options.hooks.context,kind,bytes)){
                failure={ImportError::Allocation,"Import allocation was rejected"};return false;
            }return true;
        }
        ByteSource source() noexcept {
            if(!embedded.empty())return {this,embedded.size(),
                [](void* p,std::uint64_t at,std::span<std::byte> out) noexcept {
                    auto& j=*static_cast<Job*>(p);
                    std::memcpy(out.data(),j.embedded.data()+at,out.size());
                    return true;
                },[](void* p) noexcept {return !static_cast<Job*>(p)->check();}};
            return {this,static_cast<std::uint64_t>(initial.st_size),
                [](void* context,std::uint64_t at,std::span<std::byte> output) noexcept {
                    auto& job=*static_cast<Job*>(context);
                    while(!output.empty()){
                        if(!job.check())return false;const auto amount=std::min<std::size_t>(65536,output.size());
                        auto n=files::pread(job.descriptor,output.data(),amount,static_cast<std::int64_t>(at));
                        if(n<0 && errno==EINTR)continue;
                        if(n<=0){job.failure={ImportError::IO,"Could not read the stable source descriptor"};return false;}
                        job.progress.maximumReadBytes=std::max(job.progress.maximumReadBytes,static_cast<std::uint64_t>(n));
                        if(job.phase==ImportStage::Hash || job.phase==ImportStage::Verify)job.progress.hashedBytes+=n;
                        at+=n;output=output.subspan(n);job.units+=n;
                        if(!job.checkpoint(job.phase,job.units))return false;
                    }return true;
                },[](void* context) noexcept {
                    auto& job=*static_cast<Job*>(context);
                    if(job.phase==ImportStage::Identity || job.phase==ImportStage::Waveform)
                        return !job.checkpoint(job.phase,++job.checks);
                    return !job.check();
                },request.path.c_str()};
        }
    };
    plugin::InstanceServices& assets;state::StateCoordinator& coordinator;ImportOptions options;
    mutable std::mutex mutex;std::optional<Request> pending,confirmation;std::unique_ptr<Job> job;
    std::atomic<std::uint64_t> latest{0},cancelled{0},sealed{0};ImportTelemetry status;
    SamplePreview display;
    std::array<char,64> osBuild{};
    Impl(plugin::InstanceServices& a,state::StateCoordinator& c,ImportOptions o):assets(a),coordinator(c),options(o){
#ifdef _WIN32
        std::copy_n("Windows x64",12,osBuild.begin());
#else
        std::size_t size=osBuild.size();if(::sysctlbyname("kern.osversion",osBuild.data(),&size,nullptr,0)!=0)std::copy_n("unknown",8,osBuild.begin());
#endif
        osBuild.back()=0;
    }
    std::uint64_t now() const noexcept {return options.hooks.nowNanoseconds?options.hooks.nowNanoseconds(options.hooks.context):monotonic();}
    std::uint64_t enqueue(Request request){
        std::lock_guard lock(mutex);
        const auto previous=latest.load();if(previous==UINT64_MAX)return 0;
        request.id=previous+1;latest.store(request.id,std::memory_order_release);confirmation.reset();pending=std::move(request);
        status={};status.request=previous+1;status.operation=pending->operation;status.stage=ImportStage::Queued;return previous+1;
    }
    state::CommitGate gate(Job& j){return {&j,[](void* p) noexcept{
        auto& j=*static_cast<Job*>(p);j.owner.mutex.lock();if(j.check())return true;j.owner.mutex.unlock();return false;
    },[](void* p,bool committed) noexcept{auto& j=*static_cast<Job*>(p);if(committed)j.owner.sealed.store(j.request.id,std::memory_order_release);j.owner.mutex.unlock();}};}
    state::PresetOptions presetOptions(Job& j){state::PresetOptions o;o.context=&j;o.commit=gate(j);
        o.cancelled=[](void* p){auto& j=*static_cast<Job*>(p);return j.owner.sealed.load()!=j.request.id && !j.check();};
        o.checkpoint=[](void* p,state::PresetStage stage,std::string_view,std::uint64_t units){auto& j=*static_cast<Job*>(p);
            if(j.owner.sealed.load()==j.request.id)return 0;
            const auto phase=stage==state::PresetStage::Commit?ImportStage::Publish:
                stage==state::PresetStage::FileSync || stage==state::PresetStage::DirectorySync || stage==state::PresetStage::Verify?ImportStage::Verify:ImportStage::Hash;
            return j.checkpoint(phase,units)?0:ECANCELED;};return o;
    }
    void report(const Job& value) noexcept {
        std::lock_guard lock(mutex);if(status.request==value.request.id && cancelled.load()!=value.request.id)status=value.progress;
    }
    void discard() noexcept {
        if(!job)return;
        if(job->generation){assets.cancelReady(job->generation);assets.reclaim();job->generation={};}
        if(job->restoration){coordinator.cancelRestoration(*job->restoration);job->restoration.reset();}
    }
    void finishFailure() noexcept {
        if(!job)return;discard();auto& j=*job;j.check();j.progress.status=j.failure;
        j.progress.stage=j.timedOut?ImportStage::TimedOut:j.failure.error==ImportError::Cancelled?ImportStage::Cancelled:ImportStage::Failed;
        j.progress.performancePassed=false;j.progress.generation={};
        {std::lock_guard lock(mutex);if(status.request==j.request.id){
            if(j.request.automatic){
                // The original silent restore remains authoritative. Report
                // a present but different file distinctly from absent media.
                if(j.failure.error==ImportError::IdentityMismatch)display.availability=MediaAvailability::Changed;
                j.progress.availability=display.availability;
            }
            status=j.progress;
        }}
        job.reset();
    }
    void mediaWork(){
        auto& j=*job;auto preset=presetOptions(j);Generation generation;auto patch=std::make_unique<state::PatchState>();
        {std::lock_guard lock(mutex);generation=display.generation;}
        if((j.request.operation==MediaOperation::SavePortable || j.request.operation==MediaOperation::SaveSettings) && !j.request.overwrite){
            if(!j.checkpoint(ImportStage::Open)){finishFailure();return;}
            files::Info named{};const auto exists=files::lstat(j.request.path.c_str(),&named)==0;
            if(exists){
                auto destination=state::inspectPresetDestination(j.request.path,preset);
                if(!destination || !j.check()){if(j.failure)j.failure={ImportError::IO,"Could not inspect the portable destination; choose a different file"};finishFailure();return;}
                bool waiting=false;
                {std::lock_guard lock(mutex);if(j.check()){
                    waiting=true;j.request.overwrite=*destination;j.progress.stage=ImportStage::AwaitingOverwrite;j.progress.resultPath.set(j.request.path);
                    status=j.progress;confirmation=std::move(j.request);
                }}
                if(waiting){job.reset();return;}finishFailure();return;
            }
            if(errno!=ENOENT){j.failure={ImportError::IO,"Could not inspect the portable destination"};finishFailure();return;}
        }
        bool succeeded=false;
        if(j.request.operation==MediaOperation::Collect){
            state::CollectionOptions o;o.context=&j;o.commit=gate(j);o.cancelled=preset.cancelled;
            o.checkpoint=[](void* p,state::CollectionStage stage,std::string_view,std::uint64_t units){auto& j=*static_cast<Job*>(p);
                const auto phase=stage==state::CollectionStage::ReferenceCommit?ImportStage::Publish:
                    stage==state::CollectionStage::FileSync || stage==state::CollectionStage::DirectorySync || stage==state::CollectionStage::Verify?ImportStage::Verify:ImportStage::Hash;
                return j.checkpoint(phase,units)?0:ECANCELED;};
            state::ProjectCollector collector(assets,coordinator,o);const auto result=collector.collect(j.request.path,generation);succeeded=bool(result);j.progress.resultPath.set(result.path);
            if(!succeeded && j.failure)j.failure={result.error==state::CollectionError::Cancelled?ImportError::Cancelled:ImportError::IO,
                result.error==state::CollectionError::InvalidRoot || result.error==state::CollectionError::Containment?"Collection failed: choose a writable project folder":
                result.error==state::CollectionError::NoSample?"Collection needs a prepared sample":
                result.error==state::CollectionError::Busy?"Collection is busy; retry after pending edits finish":"Collection failed; the previous reference is retained"};
        }else {
            state::PortablePreset writer(assets,coordinator,preset);const auto result=writer.save(j.request.path,generation,j.request.overwrite,
                j.request.operation==MediaOperation::SaveSettings?state::PresetContent::Settings:state::PresetContent::Complete);succeeded=bool(result);
            j.progress.resultPath.set(result.path);j.progress.retainedBackup.set(result.retainedBackup);j.progress.cleanupError=result.cleanupError;
            if(!succeeded && j.failure)j.failure={result.error==state::PresetError::Cancelled?ImportError::Cancelled:ImportError::IO,
                result.error==state::PresetError::SourceProtected?"This file is a protected source; choose a different portable preset filename":
                result.error==state::PresetError::Conflict?"Portable destination changed or conflicts with another file; choose it again":
                result.error==state::PresetError::NoSample?"Portable save needs a prepared sample":"Portable save failed; the previous patch is retained"};
        }
        if(!succeeded){finishFailure();return;}
        const bool havePatch=coordinator.saveValues(*patch);
        {std::lock_guard lock(mutex);
            if(j.request.operation==MediaOperation::Collect){
                if(havePatch){display.path=patch->media.location;display.reference=patch->media.kind;display.libraryReference=libraryReference(patch->media);}
                stateChanges.fetch_add(1,std::memory_order_release);
            }
            j.progress.stage=ImportStage::Ready;j.progress.status={};j.progress.generation=display.generation;j.progress.availability=display.availability;
            if(havePatch)j.progress.stateRevision=patch->acceptedRevision;
            if(status.request==j.request.id)status=j.progress;
        }
        job.reset();
    }
    std::unique_ptr<const SampleAsset> buildPortable(Job& j){
        auto source=j.source();const auto& saved=*j.request.restored;
        if(!j.checkpoint(ImportStage::Probe) || !j.allocation(ImportAllocation::CodecScratch,options.scratchLimit))return {};
        state::PresetOptions options;options.context=&j;options.cancelled=[](void* p){return !static_cast<Job*>(p)->check();};
        j.portable=std::make_unique<state::PortableReader>(options);
        const auto opened=j.portable->open(j.request.path);if(opened!=state::PresetError::None){if(j.failure)j.failure={opened==state::PresetError::Cancelled?ImportError::Cancelled:ImportError::Malformed,"Portable container validation failed; previous patch retained"};return {};}
        const auto& stored=*j.portable->patch();
        if(stored.sample!=saved.sample){j.unavailable=true;j.progress.availability=MediaAvailability::Changed;return {};}
        if(stored.media.payloadOffset!=saved.media.payloadOffset || stored.media.payloadBytes!=saved.media.payloadBytes || stored.media.storage!=saved.media.storage){j.failure={ImportError::Malformed,"Saved portable payload range or storage type disagrees with the container"};return {};}
        if(!j.stable() || !j.checkpoint(ImportStage::Decode) || !j.allocation(ImportAllocation::Pcm,512*MiB))return {};
        auto decoded=j.portable->decode();if(!decoded){if(j.failure)j.failure={j.portable->error()==state::PresetError::Cancelled?ImportError::Cancelled:ImportError::IdentityMismatch,"Portable PCM failed canonical identity validation"};return {};}
        auto& audio=*decoded;j.progress.decodedFrames=audio.frames;j.progress.codecScratchBytes=2*MiB;
        if(!j.checkpoint(ImportStage::Identity) || !j.checkpoint(ImportStage::Waveform) || !j.allocation(ImportAllocation::Waveform,this->options.waveformLimit))return {};
        auto waveform=buildWaveform(audio,source,this->options.waveformLimit);if(!waveform.status){if(j.failure)j.failure=waveform.status;return {};}
        j.progress.waveformBytes=waveform.points.capacity()*sizeof(WavePoint);
        if(!j.checkpoint(ImportStage::Verify) || !j.stable() || !j.portable->stable() || !j.allocation(ImportAllocation::Publication,sizeof(SampleAsset)))return {};
        j.identity=saved.sample;j.provenance=saved.provenance;j.media=saved.media;
        if(saved.provenance.originalChannels>2)audio.warnings|=frontPairWarning;if(saved.provenance.sanitized)audio.warnings|=nonFiniteWarning;
        j.preview.request=j.request.id;j.preview.identity=j.identity;j.preview.provenance=j.provenance;j.preview.path=j.media.location;j.preview.warnings=audio.warnings;
        std::uint64_t count=(audio.frames+255)/256,offset=0;while(count>j.preview.points.size()){offset+=count;count=(count+1)/2;j.preview.framesPerPoint*=2;}
        j.preview.pointCount=static_cast<unsigned>(count);std::copy_n(waveform.points.begin()+offset,count,j.preview.points.begin());
        return std::make_unique<const SampleAsset>(j.identity,j.provenance,std::move(audio.pcm),std::move(waveform.points),audio.warnings);
    }
    std::unique_ptr<const SampleAsset> build(Job& j){
        if(j.request.restored && j.request.restored->media.kind==state::ReferenceKind::PortablePayload)return buildPortable(j);
        auto source=j.source();
        if(!j.checkpoint(ImportStage::Probe) || !j.allocation(ImportAllocation::CodecScratch,options.scratchLimit))return {};
        auto description=probe(source);if(!description.status){j.failure=description.status;return {};}
        if(!j.stable())return {};
        if(description.info->frames){auto valid=validateImportSize(source.size,description.info->frames,description.info->rate,std::min(description.info->channels,2u));if(!valid){j.failure=valid;return {};}}
        if(!j.original){
            if(!j.checkpoint(ImportStage::Hash))return {};
            j.original=state::hashFile(source);
        }
        const auto& original=*j.original;if(!original.status){if(j.failure)j.failure=original.status;return {};}
        if(!j.stable() || !j.checkpoint(ImportStage::Decode) || !j.stable())return {};
        if(!j.allocation(ImportAllocation::Pcm,512*MiB))return {};
        CodecMemoryScope scratch(options.scratchLimit-fixedDecodeScratch);
        auto decoded=decodeAudio(source);j.progress.codecScratchBytes=fixedDecodeScratch+scratch.peakBytes();if(!j.stable())return {};
        if(!decoded.status){if(j.failure)j.failure=decoded.status;return {};}
        auto& audio=*decoded.audio;j.progress.decodedFrames=audio.frames;
        auto valid=validateImportSize(source.size,audio.frames,audio.rate,audio.channels);if(!valid){j.failure=valid;return {};}
        if(!j.checkpoint(ImportStage::Identity))return {};
        auto identity=state::identifyAudio(audio,&source);if(!identity.status){if(j.failure)j.failure=identity.status;return {};}
        auto provenance=state::describeSource(*description.info,audio,original,osBuild.data());if(!provenance.status){j.failure=provenance.status;return {};}
        if(!j.checkpoint(ImportStage::Waveform)||!j.allocation(ImportAllocation::Waveform,options.waveformLimit))return {};
        auto waveform=buildWaveform(audio,source,options.waveformLimit);if(!waveform.status){if(j.failure)j.failure=waveform.status;return {};}
        j.progress.waveformBytes=waveform.points.capacity()*sizeof(WavePoint);
        if(!j.checkpoint(ImportStage::Verify))return {};
        auto verified=state::hashFile(source);if(!verified.status){if(j.failure)j.failure=verified.status;return {};}
        if(!j.stable())return {};
        if(verified.digest!=original.digest){j.failure={ImportError::ChangedSource,"Source content changed during import"};return {};}
        if(!j.allocation(ImportAllocation::Publication,sizeof(SampleAsset)))return {};
        j.identity=identity.identity;j.provenance=provenance.provenance;j.media.kind=j.embedded.empty()?state::ReferenceKind::ExternalFile:state::ReferenceKind::FactoryDemo;
        if(!j.media.location.set(j.request.path)){j.failure={ImportError::Malformed,"Source pathname is too long"};return {};}
        j.media.playable=j.identity;j.media.referencedFile=original.digest;j.media.referencedBytes=original.bytes;j.media.storage=std::holds_alternative<IntegerPlanes>(audio.pcm)?state::Storage::Int32Pcm:state::Storage::Float32Pcm;
        if(!j.request.restored && !j.request.projectMedia && j.embedded.empty())j.rememberLibrary(j.media);
        if(j.request.relink){
            if(j.identity!=j.request.expected){j.failure={ImportError::IdentityMismatch,"Selected audio does not match the saved sample; use Replace to choose different audio"};return {};}
            j.provenance=j.request.retainedProvenance;
            if(j.request.projectMedia){j.media=*j.request.projectMedia;j.media.rootHint={};j.media.rootHint.set(j.project->root);j.media.referencedBytes=original.bytes;}
        }
        if(j.request.restored){
            const auto& saved=*j.request.restored;
            // The same source bytes can decode differently after a codec change.
            // Such a result cannot silently replace the saved playable identity.
            if(j.identity!=saved.sample){j.unavailable=true;j.progress.availability=MediaAvailability::Changed;return {};}
            j.identity=saved.sample;j.provenance=saved.provenance;j.media=saved.media;
        }
        j.preview.request=j.request.id;j.preview.identity=j.identity;j.preview.provenance=j.provenance;
        j.preview.path=j.media.location;j.preview.warnings=audio.warnings;
        std::uint64_t count=(audio.frames+255)/256,offset=0;
        while(count>j.preview.points.size()){offset+=count;count=(count+1)/2;j.preview.framesPerPoint*=2;}
        j.preview.pointCount=static_cast<unsigned>(count);
        std::copy_n(waveform.points.begin()+offset,count,j.preview.points.begin());
        return std::make_unique<const SampleAsset>(j.identity,j.provenance,std::move(audio.pcm),std::move(waveform.points),audio.warnings);
    }
};
ImportService::ImportService(plugin::InstanceServices& a,state::StateCoordinator& c,ImportOptions o):impl(std::make_unique<Impl>(a,c,o)){}
ImportService::~ImportService(){impl->discard();} // Owner destroys after worker/audio quiescence.
std::uint64_t ImportService::request(std::string_view path){
    if(path.empty() || path.size()>4096 || path.find('\0')!=path.npos)return 0;
    try {
        if(impl->options.hooks.allowAllocation && !impl->options.hooks.allowAllocation(impl->options.hooks.context,ImportAllocation::Request,path.size()+1))return 0;
        Impl::Request request;request.path=path;request.accepted=impl->now();
        return impl->enqueue(std::move(request));
    }catch(...){return 0;}
}
std::uint64_t ImportService::requestRelink(std::string_view path){
    if(path.empty() || path.size()>4096 || path.find('\0')!=path.npos)return 0;
    try {
        const auto started=impl->now();state::PatchState patch;if(!impl->coordinator.saveValues(patch) || !patch.hasSample)return 0;
        if(impl->options.hooks.allowAllocation && !impl->options.hooks.allowAllocation(impl->options.hooks.context,ImportAllocation::Request,path.size()+1))return 0;
        Impl::Request request;request.path=path;request.accepted=started;request.operation=MediaOperation::Relink;request.relink=true;request.expected=patch.sample;request.retainedProvenance=patch.provenance;
        return impl->enqueue(std::move(request));
    }catch(...){return 0;}
}
std::uint64_t ImportService::clockNow() const noexcept {return impl->now();}
std::uint64_t ImportService::requestProjectFolder(std::string_view root,bool automatic){
    if(!state::localAbsolutePath(root) || root.size()>4096 || root.find('\0')!=root.npos)return 0;
    try {
        auto patch=std::make_unique<state::PatchState>();if(!impl->coordinator.saveValues(*patch) || !patch->hasSample || patch->media.kind!=state::ReferenceKind::ProjectRelative || !state::ProjectDirectory::validRelative(patch->media.location.view()))return 0;
        Impl::Request request;request.accepted=impl->now();request.operation=MediaOperation::ProjectFolder;request.relink=true;request.expected=patch->sample;request.retainedProvenance=patch->provenance;request.projectMedia=patch->media;request.projectRoot=root;request.automatic=automatic;
        return impl->enqueue(std::move(request));
    }catch(...){return 0;}
}
bool ImportService::deadlineExpired(std::uint64_t started) const noexcept {
    const auto now=impl->now();return now<started || now-started>=impl->options.timeoutNanoseconds;
}
std::uint64_t ImportService::requestMedia(MediaOperation operation,std::string_view path){
    if(operation==MediaOperation::Replace)return request(path);
    if(operation==MediaOperation::Relink)return requestRelink(path);
    if(operation==MediaOperation::ProjectFolder)return requestProjectFolder(path);
    if(operation==MediaOperation::Factory){
        if(path.empty() || path.size()>128)return 0;
        Impl::Request request;
        request.operation=operation;
        request.accepted=impl->now();
        request.path=path;
        return impl->enqueue(std::move(request));
    }
    if(operation!=MediaOperation::Collect && operation!=MediaOperation::SaveSettings && operation!=MediaOperation::LoadSettings && operation!=MediaOperation::SavePortable && operation!=MediaOperation::LoadPortable)return 0;
    if(!state::localAbsolutePath(path) || path.size()>4096 || path.find('\0')!=path.npos)return 0;
    try {
        if(impl->options.hooks.allowAllocation && !impl->options.hooks.allowAllocation(impl->options.hooks.context,ImportAllocation::Request,path.size()+1))return 0;
        Impl::Request request;request.operation=operation;request.path=path;request.accepted=impl->now();return impl->enqueue(std::move(request));
    }catch(...){return 0;}
}
bool ImportService::confirmOverwrite(std::uint64_t id,bool confirmed){
    std::lock_guard lock(impl->mutex);
    if(!id || !impl->confirmation || impl->confirmation->id!=id || impl->status.request!=id || impl->status.stage!=ImportStage::AwaitingOverwrite)return false;
    if(!confirmed){impl->cancelled.store(id,std::memory_order_release);impl->confirmation.reset();impl->status.stage=ImportStage::Cancelled;return true;}
    // The worker inspected this exact destination before the prompt. No hash or
    // filesystem call runs here; the saver rechecks its token before replacement.
    impl->confirmation->accepted=impl->now();impl->pending=std::move(impl->confirmation);impl->confirmation.reset();impl->status.stage=ImportStage::Queued;return true;
}
std::uint64_t ImportService::requestRestoration(const state::PatchState& patch,std::uint64_t started){
    try {
        if(deadlineExpired(started))return 0;
        if(impl->options.hooks.allowAllocation && !impl->options.hooks.allowAllocation(impl->options.hooks.context,ImportAllocation::Request,sizeof(state::PatchState)))return 0;
        Impl::Request request;request.operation=MediaOperation::Restore;request.path=patch.media.location.view();request.accepted=started;request.restored=std::make_unique<state::PatchState>(patch);
        return impl->enqueue(std::move(request));
    }catch(...){return 0;}
}
bool ImportService::cancel(std::uint64_t id) noexcept {
    std::lock_guard lock(impl->mutex);
    if(!id || impl->status.request!=id || impl->sealed.load()==id || impl->status.stage==ImportStage::Ready || impl->status.stage==ImportStage::Failed || impl->status.stage==ImportStage::TimedOut || impl->status.stage==ImportStage::Cancelled)return false;
    impl->confirmation.reset();
    impl->cancelled.store(id,std::memory_order_release);impl->status.stage=ImportStage::Cancelled;impl->status.status={ImportError::Cancelled,"Import cancelled"};return true;
}
ImportTelemetry ImportService::telemetry() const {std::lock_guard lock(impl->mutex);return impl->status;}
SamplePreview ImportService::preview() const {std::lock_guard lock(impl->mutex);return impl->display;}
std::uint64_t ImportService::stateChangeCount() const noexcept {return impl->stateChanges.load(std::memory_order_acquire);}
bool ImportService::work(){
    if(!impl->assets.bindWorker())return false;
    impl->coordinator.reclaimRestorations(&impl->assets,[](void* context,Generation generation){static_cast<plugin::InstanceServices*>(context)->cancelReady(generation);});
    impl->assets.reclaim();
    try {
        if(impl->job && !impl->job->check())impl->finishFailure();
        if(!impl->job){std::lock_guard lock(impl->mutex);if(!impl->pending)return false;impl->job=std::make_unique<Impl::Job>(*impl,std::move(*impl->pending));impl->pending.reset();}
        auto& j=*impl->job;
        if(!j.check()){impl->finishFailure();return true;}
        if(j.request.operation==MediaOperation::Collect || j.request.operation==MediaOperation::SavePortable || j.request.operation==MediaOperation::SaveSettings){impl->mediaWork();return true;}
        if((j.request.operation==MediaOperation::Factory || j.request.operation==MediaOperation::LoadSettings) && !j.settings){
            if(j.request.operation==MediaOperation::LoadSettings){
                j.settings=state::readSettings(j.request.path,impl->presetOptions(j));
            }else{
                for(const auto& preset:state::factoryPresets()){
                    if(preset.name==j.request.path)j.settings=preset.settings;
                }
            }
            if(!j.settings){
                j.failure={ImportError::Malformed,"Invalid preset. Current sound retained."};
                impl->finishFailure();return true;
            }
            {
                std::lock_guard lock(impl->mutex);
                const auto& current=impl->display;
                j.keepSample=current.availability!=MediaAvailability::Empty &&
                    (current.reference!=state::ReferenceKind::FactoryDemo ||
                     current.availability!=MediaAvailability::Playable ||
                     current.path.view()==state::demoLocations[unsigned(j.settings->demo)]);
                if(j.keepSample)j.preview=current;
            }
            auto label=std::string_view(j.request.path);
            if(j.request.operation==MediaOperation::LoadSettings){
                label.remove_prefix(label.find_last_of(state::windowsPath(label)?"/\\":"/")+1);
                label=label.substr(0,label.rfind('.'));
            }
            j.settings->label.set(label);
            if(j.keepSample){
                j.progress.availability=j.preview.availability;
            }else{
                j.request.path=state::demoLocations[unsigned(j.settings->demo)];
                j.embedded=state::demoAudio(j.settings->demo);
            }
        }
        if(j.request.operation==MediaOperation::LoadPortable && !j.request.restored){
            if(!j.checkpoint(ImportStage::Open)){impl->finishFailure();return true;}
            auto reader=std::make_unique<state::PortableReader>(impl->presetOptions(j));
            if(reader->open(j.request.path)!=state::PresetError::None || !j.check()){
                if(j.failure)j.failure={ImportError::Malformed,"Portable preset could not be validated; previous patch retained"};impl->finishFailure();return true;
            }
            j.request.restored=std::make_unique<state::PatchState>(*reader->patch());j.request.path=j.request.restored->media.location.view();j.portable=std::move(reader);
        }
        if(j.request.restored && !j.restoration){
            if(j.request.operation==MediaOperation::LoadPortable){
                j.rememberLibrary(j.request.restored->media);
                auto name=std::string_view(j.request.path);
                name.remove_prefix(name.find_last_of(state::windowsPath(name)?"/\\":"/")+1);
                j.request.restored->presetName={};
                j.request.restored->presetName.set(name.substr(0,name.rfind('.')));
            }
            j.restoration=impl->coordinator.stageRestoration(*j.request.restored);
            if(!j.restoration){j.failure={ImportError::Allocation,"No state generation is available for transactional restoration"};impl->finishFailure();return true;}
            const auto& saved=*j.request.restored;
            if(j.request.operation==MediaOperation::Restore)j.resolveLibrary(saved.media);
            j.preview.request=j.request.id;j.preview.identity=saved.sample;j.preview.provenance=saved.provenance;j.preview.path=saved.media.location;
            if(!saved.hasSample){j.referenceChecked=j.unavailable=true;j.progress.availability=MediaAvailability::Empty;}
            else if(saved.media.kind==state::ReferenceKind::FactoryDemo){
                auto demo=state::findDemo(saved.media.location.view());
                if(!demo){j.failure={ImportError::Malformed,"Unknown demo source"};impl->finishFailure();return true;}
                j.embedded=state::demoAudio(*demo);
            }
            else if(saved.media.kind==state::ReferenceKind::ProjectRelative){
                if(!state::ProjectDirectory::validRelative(saved.media.location.view())){j.failure={ImportError::Malformed,"Invalid project-relative media path"};impl->finishFailure();return true;}
                j.request.projectRoot=saved.media.rootHint.view();
            }
            else if(saved.media.kind!=state::ReferenceKind::ExternalFile && saved.media.kind!=state::ReferenceKind::PortablePayload){
                j.failure={ImportError::Unsupported,"This media reference requires the collection or portable-preset loader"};impl->finishFailure();return true;
            }
        }
        if(!j.generation && !j.unavailable && !j.keepSample){
            // Validate the descriptor and source-size limit before waiting for
            // PCM retirement. Invalid sources require no third decoded asset,
            // and must still reject when the host is not consuming replacements.
            // The allocation gate below continues to bound decoded generations.
            if(j.descriptor<0 && j.embedded.empty()){
                if(!j.checkpoint(ImportStage::Open)){impl->finishFailure();return true;}
                const auto* projectMedia=j.request.projectMedia?&*j.request.projectMedia:(j.request.restored && j.request.restored->media.kind==state::ReferenceKind::ProjectRelative?&j.request.restored->media:nullptr);
                if(projectMedia){
                    auto relative=projectMedia->location.view();
                    if(!j.openProject(j.request.projectRoot,relative) &&
                       j.request.operation==MediaOperation::Restore && impl->options.projectRoot &&
                       (errno==ENOENT || errno==ENOTDIR || !state::localAbsolutePath(j.request.projectRoot))){
                        // Never bypass an existing but changed file, or override a
                        // manual selection. Only try the explicitly selected root.
                        const int originalError=errno;
                        auto selected=impl->options.projectRoot();
                        if(selected.empty())errno=originalError;
                        else if(j.openProject(selected,relative))j.mappedRoot=j.project->root;
                    }
                }else if(!state::localAbsolutePath(j.request.path))errno=ENOENT;
                else j.descriptor=files::open(j.request.path.c_str(),O_RDONLY|O_CLOEXEC|O_NONBLOCK|(j.mappedRoot.empty()?0:O_NOFOLLOW));
                if(j.descriptor<0 && j.request.operation==MediaOperation::Restore && (errno==ENOENT || errno==ENOTDIR || (j.project && (errno==ELOOP || errno==ESTALE || errno==EINVAL)))){
                    j.referenceChecked=j.unavailable=true;j.progress.availability=MediaAvailability::Missing;
                }else if(j.descriptor<0 || files::fstat(j.descriptor,&j.initial)!=0 || !S_ISREG(j.initial.st_mode) || j.initial.st_size<0){
                    j.failure={ImportError::IO,"Choose a readable regular audio file"};impl->finishFailure();return true;
                }
                if(!j.unavailable && std::uint64_t(j.initial.st_size)>maximumSource){j.failure={ImportError::SourceLimit,"Source file exceeds 2 GiB"};impl->finishFailure();return true;}
            }
            if((j.request.restored || j.request.projectMedia) && !j.referenceChecked){
                if(!j.checkpoint(ImportStage::Hash)){impl->finishFailure();return true;}
                j.original=state::hashFile(j.source());
                if(!j.original->status || !j.stable()){
                    if(j.failure)j.failure=j.original->status;impl->finishFailure();return true;
                }
                j.referenceChecked=true;
                const auto& reference=j.request.projectMedia?*j.request.projectMedia:j.request.restored->media;
                if(j.original->digest!=reference.referencedFile || (reference.referencedBytes && j.original->bytes!=reference.referencedBytes)){
                    if(j.request.operation==MediaOperation::LoadPortable){j.failure={ImportError::ChangedSource,"Portable preset changed during loading; previous patch retained"};impl->finishFailure();return true;}
                    if(j.request.projectMedia){j.failure={ImportError::IdentityMismatch,"Selected project folder does not contain the saved media bytes"};impl->finishFailure();return true;}
                    j.unavailable=true;j.progress.availability=MediaAvailability::Changed;
                }
            }
            if(!j.unavailable){
                if(impl->assets.assetCount()>=2){j.checkpoint(ImportStage::Retirement);if(!j.check())impl->finishFailure();return true;}
                if(impl->options.scratchLimit<fixedDecodeScratch || impl->options.scratchLimit>128*MiB || impl->options.waveformLimit>16*MiB){j.failure={ImportError::MemoryLimit,"Import scratch or waveform reservation exceeds its ceiling"};impl->finishFailure();return true;}
                const auto reservation=512*MiB+impl->options.scratchLimit+impl->options.waveformLimit+sizeof(SampleAsset);
                auto builder=[](void* context)->std::unique_ptr<const SampleAsset>{auto& job=*static_cast<Impl::Job*>(context);job.progress.peakAccountedBytes=job.owner.assets.accountedBytes();return job.owner.build(job);};
                auto handle=impl->assets.prepare(512*MiB,reservation,builder,&j);
                if(!handle && !j.unavailable){if(j.failure)j.failure={ImportError::Allocation,"Could not prepare the sample within the instance budget"};impl->finishFailure();return true;}
                if(handle)j.generation=*handle;
            }
        }
        // Only replace the saved reference after both the file digest and
        // decoded identity match. Missing or changed media keeps the original.
        if(j.generation && !j.mappedRoot.empty()){
            auto& media=j.request.restored->media;
            if(media.kind!=state::ReferenceKind::ProjectRelative){
                media.location={};
                media.location.set(j.request.path);
            }
            media.rootHint={};
            media.rootHint.set(j.mappedRoot);
            j.preview.path=media.location;
            impl->coordinator.cancelRestoration(*j.restoration);
            j.restoration=impl->coordinator.stageRestoration(*j.request.restored);
            if(!j.restoration){j.failure={ImportError::Allocation,"Cannot stage the verified media reference"};impl->finishFailure();return true;}
            j.mappedRoot.clear();
        }
        if(!j.checkpoint(ImportStage::Publish) || (j.descriptor>=0 && !j.stable())){impl->finishFailure();return true;}
        state::Accepted accepted;auto committedPatch=std::make_unique<state::PatchState>();
        {std::lock_guard lock(impl->mutex);
            if(j.check()){
                if(j.keepSample)accepted=impl->coordinator.applyPreset(*j.settings);
                else if(j.restoration){if(impl->coordinator.commitRestoration(*j.restoration,j.generation))accepted.status=state::AcceptStatus::Accepted;}
                else if(j.request.relink)accepted=impl->coordinator.relinkSample(j.generation,j.request.expected,j.media,j.request.projectMedia?&*j.request.projectMedia:nullptr);
                else accepted=impl->coordinator.replaceSample(j.generation,j.identity,j.provenance,j.media,
                    j.settings?&*j.settings:nullptr);
            }
            if(accepted.status==state::AcceptStatus::Accepted){j.progress.generation=j.keepSample?j.preview.generation:j.generation;j.progress.stage=ImportStage::Ready;j.progress.status={};j.progress.performancePassed=true;
                if(j.generation)j.progress.availability=MediaAvailability::Playable;
                if(j.request.operation==MediaOperation::ProjectFolder && j.project)
                    j.progress.resultPath.set(j.project->root);
                if(impl->coordinator.saveValues(*committedPatch)){
                    j.progress.stateRevision=committedPatch->acceptedRevision;
                    j.preview.reference=committedPatch->media.kind;
                    j.preview.libraryReference=libraryReference(committedPatch->media);
                    j.preview.presetName=committedPatch->presetName;
                }
                j.preview.restoredRequest=(j.settings || j.request.operation==MediaOperation::LoadPortable || j.request.operation==MediaOperation::Restore)?j.request.id:impl->display.restoredRequest;
                j.preview.availability=j.progress.availability;j.preview.generation=j.progress.generation;impl->display=j.preview;impl->status=j.progress;j.generation={};j.restoration.reset();
                if(!j.request.automatic && j.request.operation!=MediaOperation::Restore)impl->stateChanges.fetch_add(1,std::memory_order_release);
            }
        }
        if(accepted.status==state::AcceptStatus::Accepted){impl->job.reset();return true;}
        if(accepted.status==state::AcceptStatus::Busy)return true;
        if(j.failure)j.failure={ImportError::Malformed,"Could not publish a coherent sample patch"};impl->finishFailure();return true;
    }catch(...){
        if(impl->job){impl->job->failure={ImportError::Allocation,"Import preparation failed without replacing the prior sample"};impl->finishFailure();}
        return true;
    }
}
}
