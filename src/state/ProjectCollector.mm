// SPDX-License-Identifier: AGPL-3.0-only
#include "platform/Random.h"
#include "ProjectCollector.h"
#include "ProjectDirectory.h"
#include "MediaIdentity.h"
#include <algorithm>
#include <bit>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
namespace marbls::state {
namespace {
struct Descriptor {int value=-1;~Descriptor(){if(value>=0)files::close(value);}};
struct Lease {
    plugin::InstanceServices& assets;sample::Generation generation;
    ~Lease(){if(generation)assets.releaseLease(generation);}
};
struct Temporary {
    int directory=-1;Descriptor file;std::string name;files::Info identity{};bool owned=false;
    ~Temporary(){files::Info named{};if(owned && files::fstatat(directory,name.c_str(),&named,AT_SYMLINK_NOFOLLOW)==0 && sameFileIdentity(identity,named))files::unlinkat(directory,name.c_str(),0);}
    bool intact() const noexcept {files::Info held{},named{};return owned && files::fstat(file.value,&held)==0 && files::fstatat(directory,name.c_str(),&named,AT_SYMLINK_NOFOLLOW)==0 && sameFileIdentity(identity,held) && sameFileIdentity(identity,named);}
};
bool readDescriptor(void* p,std::uint64_t at,std::span<std::byte> out) noexcept {
    int fd=*static_cast<int*>(p);
    while(!out.empty()){auto n=files::pread(fd,out.data(),out.size(),static_cast<std::int64_t>(at));if(n<0 && errno==EINTR)continue;if(n<=0)return false;out=out.subspan(n);at+=n;}return true;
}
sample::ByteSource descriptorSource(int& fd,std::uint64_t size){return {&fd,size,readDescriptor};}

std::string hex(const Digest& digest){std::string s;s.reserve(64);for(auto b:digest){s+="0123456789abcdef"[b>>4];s+="0123456789abcdef"[b&15];}return s;}
struct PcmWave {
    const sample::SampleAsset& asset;
    std::array<std::byte,44> header{};
    explicit PcmWave(const sample::SampleAsset& a):asset(a){
        auto literal=[&](unsigned at,std::string_view s){for(auto c:s)header[at++]=std::byte(c);};
        auto number=[&](unsigned at,std::uint32_t v,unsigned size){for(unsigned i=0;i<size;++i)header[at+i]=std::byte(v>>(8*i));};
        const auto channels=unsigned(a.identity.layout),data=std::uint32_t(a.identity.frames*channels*4);
        literal(0,"RIFF");number(4,data+36,4);literal(8,"WAVEfmt ");number(16,16,4);number(20,std::holds_alternative<sample::IntegerPlanes>(a.pcm)?1:3,2);
        number(22,channels,2);number(24,a.identity.rate,4);number(28,a.identity.rate*channels*4,4);number(32,channels*4,2);number(34,32,2);literal(36,"data");number(40,data,4);
    }
    sample::ByteSource source(){return {this,44+asset.identity.frames*unsigned(asset.identity.layout)*4,
        [](void* p,std::uint64_t at,std::span<std::byte> out)noexcept{
            auto& w=*static_cast<PcmWave*>(p);const auto channels=unsigned(w.asset.identity.layout);
            for(auto& byte:out){if(at<44)byte=w.header[at];else{
                const auto n=(at-44)/4,frame=n/channels,channel=n%channels;std::uint32_t bits;
                if(auto* pcm=std::get_if<sample::IntegerPlanes>(&w.asset.pcm))bits=static_cast<std::uint32_t>((*pcm)[channel][frame]);
                else bits=std::bit_cast<std::uint32_t>(std::get<sample::FloatPlanes>(w.asset.pcm)[channel][frame]);
                byte=std::byte(bits>>(8*((at-44)%4)));
            }++at;}return true;
        }};}
};
struct Interrupted {};
}
CollectionResult ProjectCollector::collect(std::string_view selected,sample::Generation generation){
    CollectionResult result;
    auto fail=[&](CollectionError error,int system=0){result.error=error;result.systemError=system;throw Interrupted{};};
    auto checkpoint=[&](CollectionStage stage,std::string_view path,std::uint64_t units=0){
        if(options.checkpoint){int e=options.checkpoint(options.context,stage,path,units);if(e)fail(CollectionError::IO,e);}
        if(options.cancelled && options.cancelled(options.context))fail(CollectionError::Cancelled);
    };
    auto checkedHash=[&](sample::ByteSource original){
        struct Context {sample::ByteSource input;CollectionOptions options;} context{original,options};
        sample::ByteSource cancellable{&context,original.size,
            [](void* p,std::uint64_t at,std::span<std::byte> out)noexcept{return static_cast<Context*>(p)->input.read(at,out);},
            [](void* p)noexcept{auto& c=*static_cast<Context*>(p);return c.input.cancelled() || (c.options.cancelled && c.options.cancelled(c.options.context));}};
        auto hash=hashFile(cancellable);if(cancellable.cancelled())fail(CollectionError::Cancelled);return hash;
    };
    try {
        checkpoint(CollectionStage::Root,selected);
        if(!state::localAbsolutePath(selected) || selected.size()>4096 || selected.find('\0')!=selected.npos)fail(CollectionError::InvalidRoot);
        // Check the explicit selection before creating any owned subdirectory.
        files::Info selectedInfo{};std::string selectedPath(selected);
        if(files::status(selectedPath.c_str(),&selectedInfo)!=0 || !S_ISDIR(selectedInfo.st_mode))fail(CollectionError::InvalidRoot,errno);
        auto patch=std::make_unique<PatchState>();
        if(!coordinator.saveValues(*patch) || !patch->hasSample || !assets.acquireLease(generation))fail(CollectionError::NoSample);
        Lease lease{assets,generation};const auto* asset=assets.borrowLeased(generation);
        if(!asset || asset->identity!=patch->sample)fail(CollectionError::NoSample);
        ProjectDirectory directory;
        if(!directory.open(selected,true))fail(CollectionError::Containment,errno);
        auto contained=[&]{if(!directory.stable())fail(CollectionError::Containment,errno);};
        Descriptor original;files::Info sourceVersion{};std::string originalPath;std::unique_ptr<ProjectDirectory> originalProject;
        if(patch->media.kind==ReferenceKind::ExternalFile){originalPath=patch->media.location.view();if(localAbsolutePath(originalPath))original.value=files::open(originalPath.c_str(),O_RDONLY|O_NONBLOCK|O_CLOEXEC);}
        else if(patch->media.kind==ReferenceKind::ProjectRelative){
            originalProject=std::make_unique<ProjectDirectory>();
            if(originalProject->open(patch->media.rootHint.view(),false,patch->media.location.view())){originalPath=originalProject->root+"/"+std::string(patch->media.location.view());original.value=originalProject->openFile(patch->media.location.view());}
        }
        auto sourceStable=[&]{files::Info held{},named{};return original.value>=0 && files::fstat(original.value,&held)==0 && files::status(originalPath.c_str(),&named)==0 && sameFileVersion(sourceVersion,held) && sameFileVersion(sourceVersion,named) && (!originalProject || originalProject->stable());};
        PcmWave wave(*asset);auto input=wave.source();bool exact=false;std::string extension=".wav";
        FileDigestResult expected;
        if(original.value>=0 && files::fstat(original.value,&sourceVersion)==0 && S_ISREG(sourceVersion.st_mode) && sourceVersion.st_size>0 && sourceVersion.st_size<=2147483648ll){
            auto source=descriptorSource(original.value,sourceVersion.st_size);source.localPath=originalPath.c_str();auto hash=checkedHash(source);
            if(hash.status && sourceStable() && hash.digest==patch->media.referencedFile && (!patch->media.referencedBytes || hash.bytes==patch->media.referencedBytes)){
                auto description=sample::probe(source);
                // Compressed decoders can differ in trimming and rounding across hosts.
                // Freeze their loaded playable planes without changing provenance.
                if(description.status && description.info && sourceStable() &&
                   (description.info->encoding==sample::Encoding::IntegerPcm ||
                    description.info->encoding==sample::Encoding::FloatPcm)){
                    extension=description.info->container==sample::Container::Aiff?".aiff":".wav";input=source;expected=hash;exact=true;
                }
            }
        }
        // Cancellation is checked on every bounded source/hash/read operation.
        struct Cancellable {sample::ByteSource input;CollectionOptions options;};
        Cancellable cancellable{input,options};input={&cancellable,input.size,
            [](void* p,std::uint64_t at,std::span<std::byte> out)noexcept{return static_cast<Cancellable*>(p)->input.read(at,out);},
            [](void* p)noexcept{auto& c=*static_cast<Cancellable*>(p);return c.options.cancelled && c.options.cancelled(c.options.context);}};
        if(!exact){expected=checkedHash(input);if(!expected.status)fail(input.cancelled()?CollectionError::Cancelled:CollectionError::IO);}
        Temporary temporary;temporary.directory=directory.descriptor();
        checkpoint(CollectionStage::Create,directory.root);contained();
        for(unsigned attempt=0;attempt<32;++attempt){
            std::array<unsigned char,16> random{};platform::randomBytes(random.data(),random.size());Digest name{};std::copy(random.begin(),random.end(),name.begin());temporary.name=".tmp-"+hex(name).substr(0,32);
            temporary.file.value=files::openat(temporary.directory,temporary.name.c_str(),O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
            if(temporary.file.value>=0)break;if(errno!=EEXIST)fail(CollectionError::IO,errno);
        }
        if(temporary.file.value<0)fail(CollectionError::IO,errno);
        if(files::fstat(temporary.file.value,&temporary.identity)!=0)fail(CollectionError::IO,errno);temporary.owned=true;
        std::vector<std::byte> buffer(65536);
        for(std::uint64_t offset=0;offset<input.size;){
            checkpoint(CollectionStage::Write,directory.root+"/Samples/MARBLS/"+temporary.name,offset);contained();
            if(!temporary.intact())fail(CollectionError::Verify);
            if(exact && !sourceStable())fail(CollectionError::ChangedSource);
            const auto n=std::size_t(std::min<std::uint64_t>(buffer.size(),input.size-offset));
            if(!input.read(offset,std::span(buffer.data(),n)))fail(input.cancelled()?CollectionError::Cancelled:CollectionError::IO,errno);
            std::size_t written=0;while(written<n){auto count=files::write(temporary.file.value,buffer.data()+written,n-written);if(count<0 && errno==EINTR)continue;if(count<=0)fail(CollectionError::IO,errno);written+=count;}offset+=n;
        }
        checkpoint(CollectionStage::Verify,directory.root);contained();
        if(exact && !sourceStable())fail(CollectionError::ChangedSource);
        auto temporarySource=descriptorSource(temporary.file.value,input.size);auto verified=checkedHash(temporarySource);
        if(!temporary.intact() || !verified.status || verified.digest!=expected.digest)fail(CollectionError::Verify);
        if(exact){auto finalSource=checkedHash(input);if(!finalSource.status || finalSource.digest!=expected.digest || !sourceStable())fail(CollectionError::ChangedSource);}
        checkpoint(CollectionStage::FileSync,directory.root);contained();
        if(!files::flush(temporary.file.value))fail(CollectionError::IO,errno);result.fileSynced=true;
        files::Info verifiedVersion{};if(files::fstat(temporary.file.value,&verifiedVersion)!=0)fail(CollectionError::IO,errno);
        const auto stem=hex(patch->sample.audio);std::string filename;Descriptor published;
        for(unsigned suffix=0;suffix<10000;++suffix){
            filename=stem+(suffix?"-"+std::to_string(suffix):"")+extension;result.path=directory.root+"/Samples/MARBLS/"+filename;
            contained();
            files::Info now{};if(!temporary.intact() || files::fstat(temporary.file.value,&now)!=0 || !sameFileVersion(now,verifiedVersion))fail(CollectionError::Verify);
            int candidate=files::openat(directory.descriptor(),filename.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
            if(candidate>=0){
                Descriptor existing;existing.value=candidate;files::Info before{},after{},named{};
                if(files::fstat(candidate,&before)==0 && S_ISREG(before.st_mode) && std::uint64_t(before.st_size)==expected.bytes){
                    auto s=descriptorSource(existing.value,expected.bytes);auto hash=checkedHash(s);
                    if(hash.status && hash.digest==expected.digest && files::fstat(candidate,&after)==0 && sameFileVersion(before,after) && files::fstatat(directory.descriptor(),filename.c_str(),&named,AT_SYMLINK_NOFOLLOW)==0 && sameFileVersion(after,named)){
                        if(!files::flush(candidate))fail(CollectionError::IO,errno);
                        published.value=existing.value;existing.value=-1;result.reused=true;break;
                    }
                }continue;
            }
            if(errno!=ENOENT){if(errno==ELOOP)continue;fail(CollectionError::IO,errno);}
            // Inject the race after the absence check, immediately before the
            // atomic no-replace operation. EEXIST retries a distinct suffix.
            checkpoint(CollectionStage::Publish,result.path,suffix);contained();
            if(!temporary.intact() || files::fstat(temporary.file.value,&now)!=0 || !sameFileVersion(now,verifiedVersion))fail(CollectionError::Verify);
            if(files::publish(directory.descriptor(),temporary.name,filename,false)==0){
                temporary.owned=false;result.published=true;published.value=files::dup(temporary.file.value);if(published.value<0)fail(CollectionError::IO,errno);break;
            }
            if(errno!=EEXIST)fail(CollectionError::IO,errno);
        }
        if(!result.published && !result.reused)fail(CollectionError::IO,EEXIST);
        checkpoint(CollectionStage::DirectorySync,result.path);contained();
        if(!directory.sync())fail(CollectionError::IO,errno);result.directorySynced=files::directoryFlushSupported;
        checkpoint(CollectionStage::ReferenceCommit,result.path);contained();
        // Re-verify the actual named destination after hooks/publication/sync.
        // A concurrently changed destination never becomes the saved reference.
        files::Info before{},after{},named{};
        if(files::fstat(published.value,&before)!=0 || before.st_size<0 || std::uint64_t(before.st_size)!=expected.bytes)fail(CollectionError::Verify);
        auto finalInput=descriptorSource(published.value,expected.bytes);auto finalHash=checkedHash(finalInput);
        if(!finalHash.status || finalHash.digest!=expected.digest || files::fstat(published.value,&after)!=0 || !sameFileVersion(before,after) || files::fstatat(directory.descriptor(),filename.c_str(),&named,AT_SYMLINK_NOFOLLOW)!=0 || !sameFileVersion(after,named))fail(CollectionError::Verify);
        MediaReference media;media.kind=ReferenceKind::ProjectRelative;media.playable=patch->sample;media.referencedFile=expected.digest;media.referencedBytes=expected.bytes;
        media.storage=std::holds_alternative<sample::IntegerPlanes>(asset->pcm)?Storage::Int32Pcm:Storage::Float32Pcm;
        if(!media.location.set("Samples/MARBLS/"+filename) || !media.rootHint.set(directory.root))fail(CollectionError::InvalidRoot);
        CommitScope commit(options.commit);if(!commit)fail(CollectionError::Cancelled);
        const auto accepted=coordinator.updateReference(patch->sample,patch->media,media);
        if(accepted.status!=AcceptStatus::Accepted)fail(accepted.status==AcceptStatus::Busy?CollectionError::Busy:CollectionError::ChangedSource);
        result.referenceCommitted=true;commit.accept();
    }catch(const Interrupted&){}catch(...){result.error=CollectionError::IO;result.systemError=ENOMEM;}
    return result;
}
}
