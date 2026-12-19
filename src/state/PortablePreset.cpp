// SPDX-License-Identifier: AGPL-3.0-only
#include "platform/Random.h"
#include "PortablePreset.h"
#include "ProjectDirectory.h"
#include "MediaIdentity.h"
#include "control/ClockBridge.h"
#include "sample/WaveformAnalysis.h"
#include <bit>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
namespace marbls::state {
namespace {
constexpr std::uint64_t manifestLimit=1048576,payloadLimit=536870912;
struct Fd {int value=-1;~Fd(){if(value>=0)files::close(value);}};
struct Destination {
    Fd directory;std::string parent,leaf,path;files::Info identity{};
    bool open(std::string_view selected){
        if(!state::localAbsolutePath(selected) || selected.size()>4096 || selected.find('\0')!=selected.npos){errno=EINVAL;return false;}
        const auto at=selected.find_last_of(state::windowsPath(selected)?"/\\":"/");leaf=selected.substr(at+1);if(leaf.empty() || leaf=="." || leaf==".." || leaf.size()>255){errno=EINVAL;return false;}
        std::string source(selected.substr(0,at==2 && state::windowsPath(selected)?3:at?at:1));char* resolved=files::realpath(source.c_str(),nullptr);if(!resolved)return false;
        try{parent=resolved;}catch(...){::free(resolved);throw;}::free(resolved);path=parent+(parent.ends_with("/")?"":"/")+leaf;
        if(path.size()>4096){errno=ENAMETOOLONG;return false;}
        directory.value=files::open(parent.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);return directory.value>=0 && files::fstat(directory.value,&identity)==0;
    }
    bool stable()const noexcept {files::Info current{};return directory.value>=0 && files::lstat(parent.c_str(),&current)==0 && sameFileIdentity(identity,current);}
    int file(int flags=O_RDONLY) const noexcept {return files::openat(directory.value,leaf.c_str(),flags|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);}
};
std::uint64_t little(std::span<const std::byte> bytes,unsigned at,unsigned n){std::uint64_t value=0;for(unsigned i=0;i<n;++i)value|=std::uint64_t(std::to_integer<unsigned>(bytes[at+i]))<<(i*8);return value;}
void put(std::span<std::byte> bytes,unsigned at,std::uint64_t value,unsigned n){for(unsigned i=0;i<n;++i)bytes[at+i]=std::byte(value>>(8*i));}
struct Input {
    int descriptor=-1;std::uint64_t base=0,length=0;PresetOptions options;std::string_view path;
    PresetError failure=PresetError::None;int system=0;
    bool cancelled()noexcept {
        try{if(options.cancelled && options.cancelled(options.context))failure=PresetError::Cancelled;}catch(...){failure=PresetError::IO;}
        return failure==PresetError::Cancelled;
    }
    bool read(std::uint64_t at,std::span<std::byte> out)noexcept {
        if(cancelled() || failure!=PresetError::None)return false;
        try{if(options.checkpoint){const auto e=options.checkpoint(options.context,PresetStage::Read,path,base+at);if(e){system=e;failure=PresetError::IO;return false;}}}catch(...){failure=PresetError::IO;return false;}
        if(cancelled())return false;
        while(!out.empty()){auto n=files::pread(descriptor,out.data(),std::min<std::size_t>(65536,out.size()),base+at);if(n<0 && errno==EINTR)continue;if(n<=0){system=errno;failure=PresetError::IO;return false;}at+=n;out=out.subspan(n);if(cancelled())return false;}return true;
    }
    sample::ByteSource source(){return {this,length,[](void* p,std::uint64_t at,std::span<std::byte> out)noexcept{return static_cast<Input*>(p)->read(at,out);},[](void* p)noexcept{return static_cast<Input*>(p)->cancelled();}};}
};
PresetDestination token(const files::Info& s,const Digest& digest){return {std::uint64_t(s.st_dev),std::uint64_t(s.st_ino),std::uint64_t(s.st_size),s.st_mtimespec.tv_sec,s.st_mtimespec.tv_nsec,s.st_ctimespec.tv_sec,s.st_ctimespec.tv_nsec,digest};}
bool identityMatches(const files::Info& s,const PresetDestination& t,bool checkChange=true){return std::uint64_t(s.st_dev)==t.device && s.st_ino==t.inode && s.st_size>=0 && std::uint64_t(s.st_size)==t.bytes && s.st_mtimespec.tv_sec==t.modifiedSeconds && s.st_mtimespec.tv_nsec==t.modifiedNanoseconds && (!checkChange || (s.st_ctimespec.tv_sec==t.changedSeconds && s.st_ctimespec.tv_nsec==t.changedNanoseconds));}
std::optional<PresetDestination> inspect(int fd,PresetOptions options={},std::string_view path={}){
    files::Info initial{},after{};if(files::fstat(fd,&initial)!=0 || !S_ISREG(initial.st_mode) || initial.st_size<0 || initial.st_size>2147483648ll)return {};
    Input input{fd,0,std::uint64_t(initial.st_size),options,path};auto source=input.source();auto digest=hashFile(source);
    if(!digest.status || files::fstat(fd,&after)!=0 || !sameFileVersion(initial,after))return {};return token(after,digest.digest);
}

}
std::optional<PresetDestination> inspectPresetDestination(std::string_view path,PresetOptions options){
    try{Destination destination;if(!destination.open(path))return {};Fd fd;fd.value=destination.file();if(fd.value<0)return {};auto result=inspect(fd.value,options,path);files::Info named{};
        if(!result || !destination.stable() || files::fstatat(destination.directory.value,destination.leaf.c_str(),&named,AT_SYMLINK_NOFOLLOW)!=0 || !identityMatches(named,*result))return {};return result;
    }catch(...){return {};}
}
struct PortableReader::Impl {
    PresetOptions options;Destination destination;Fd file;files::Info initial{};
    std::unique_ptr<PatchState> state;PresetError failure=PresetError::None;int system=0;
    std::uint64_t manifestBytes=0,payloadBytes=0;
    explicit Impl(PresetOptions o):options(o){}
    bool stable()const noexcept {files::Info held{},named{};return file.value>=0 && destination.stable() && files::fstat(file.value,&held)==0 && files::fstatat(destination.directory.value,destination.leaf.c_str(),&named,AT_SYMLINK_NOFOLLOW)==0 && sameFileVersion(initial,held) && sameFileVersion(initial,named);}
    bool good(Input& input){if(input.failure!=PresetError::None){failure=input.failure;system=input.system;return false;}return true;}
    FileDigestResult hash(std::uint64_t at,std::uint64_t size){Input input{file.value,at,size,options,destination.path};auto source=input.source();auto digest=hashFile(source);if(!good(input) || !digest.status){if(failure==PresetError::None)failure=PresetError::IO;}return digest;}
};
PortableReader::PortableReader(PresetOptions options):impl(std::make_unique<Impl>(options)){}
PortableReader::~PortableReader()=default;
const PatchState* PortableReader::patch()const noexcept{return impl->failure==PresetError::None?impl->state.get():nullptr;}
PresetError PortableReader::error()const noexcept{return impl->failure;}
int PortableReader::systemError()const noexcept{return impl->system;}
bool PortableReader::stable()const noexcept{return impl->stable();}
PresetError PortableReader::open(std::string_view path){
    auto& i=*impl;auto fail=[&](PresetError e){i.state.reset();return i.failure=e;};
    try{
        if(i.file.value>=0 || !i.destination.open(path))return fail(PresetError::InvalidDestination);
        i.file.value=i.destination.file();if(i.file.value<0 || files::fstat(i.file.value,&i.initial)!=0 || !S_ISREG(i.initial.st_mode)){i.system=errno;return fail(PresetError::IO);}
        if(i.initial.st_size<portableHeaderBytes || i.initial.st_size>portableHeaderBytes+manifestLimit+payloadLimit)return fail(PresetError::Malformed);
        Input input{i.file.value,0,std::uint64_t(i.initial.st_size),i.options,i.destination.path};std::array<std::byte,92> header{};
        if(!input.read(0,header) || !i.good(input))return fail(input.failure);
        constexpr std::string_view magic="MMUCPRE1";for(unsigned n=0;n<8;++n)if(header[n]!=std::byte(magic[n]))return fail(PresetError::Malformed);
        if(little(header,8,4)!=1)return fail(PresetError::Unsupported);
        i.manifestBytes=little(header,12,8);i.payloadBytes=little(header,20,8);
        if(!i.manifestBytes || i.manifestBytes>manifestLimit || !i.payloadBytes || i.payloadBytes>payloadLimit || portableHeaderBytes+i.manifestBytes+i.payloadBytes!=std::uint64_t(i.initial.st_size))return fail(PresetError::Malformed);
        auto manifestHash=i.hash(92,i.manifestBytes);if(i.failure!=PresetError::None)return fail(i.failure);
        auto payloadHash=i.hash(92+i.manifestBytes,i.payloadBytes);if(i.failure!=PresetError::None)return fail(i.failure);
        for(unsigned n=0;n<32;++n)if(header[28+n]!=std::byte(manifestHash.digest[n]) || header[60+n]!=std::byte(payloadHash.digest[n]))return fail(PresetError::HashMismatch);
        std::vector<std::uint8_t> manifest(i.manifestBytes);if(!input.read(92,{reinterpret_cast<std::byte*>(manifest.data()),manifest.size()}) || !i.good(input))return fail(input.failure);
        i.state=std::make_unique<PatchState>();auto decoded=decodeState(manifest,*i.state);if(decoded!=StateError::None)return fail(decoded==StateError::UnsupportedVersion?PresetError::Unsupported:PresetError::Malformed);
        auto& p=*i.state;const auto& m=p.media;
        if(!p.hasSample || m.kind!=ReferenceKind::PortablePayload || m.location.view()!=portableSelfLocation || !m.rootHint.view().empty() || m.referencedFile!=Digest{} || m.referencedBytes || m.payloadOffset!=92+i.manifestBytes || m.payloadBytes!=i.payloadBytes || i.payloadBytes!=p.sample.frames*unsigned(p.sample.layout)*4 || !control::ClockBridge::validSavedClock(p.working.bridge) || (p.replay.revision && !control::ClockBridge::validSavedClock(p.replay.working.bridge)))return fail(PresetError::Malformed);
        auto complete=i.hash(0,i.initial.st_size);if(i.failure!=PresetError::None)return fail(i.failure);if(!i.stable())return fail(PresetError::Conflict);
        p.media.location={};if(!p.media.location.set(i.destination.path))return fail(PresetError::Malformed);p.media.referencedFile=complete.digest;p.media.referencedBytes=complete.bytes;return PresetError::None;
    }catch(...){i.system=ENOMEM;return fail(PresetError::IO);}
}
std::optional<sample::DecodedAudio> PortableReader::decode(){
    auto& i=*impl;auto fail=[&](PresetError e)->std::optional<sample::DecodedAudio>{i.failure=e;return {};};
    try{
        if(!patch() || !i.stable())return fail(PresetError::Conflict);
        const auto& p=*i.state;sample::DecodedAudio audio;audio.rate=p.sample.rate;audio.channels=audio.sourceChannels=unsigned(p.sample.layout);audio.frames=audio.rawFrames=audio.validEnd=p.sample.frames;audio.depth=32;audio.decoder="MARBLS Portable/1";
        if(p.media.storage==Storage::Int32Pcm){sample::IntegerPlanes planes;for(unsigned c=0;c<audio.channels;++c)planes[c].resize(audio.frames);audio.pcm=std::move(planes);}
        else {sample::FloatPlanes planes;for(unsigned c=0;c<audio.channels;++c)planes[c].resize(audio.frames);audio.pcm=std::move(planes);}
        Input input{i.file.value,p.media.payloadOffset,p.media.payloadBytes,i.options,i.destination.path};std::vector<std::byte> buffer(65536);
        for(unsigned channel=0;channel<audio.channels;++channel)for(std::uint64_t frame=0;frame<audio.frames;){
            const auto frames=std::min<std::uint64_t>(buffer.size()/4,audio.frames-frame);if(!input.read((channel*audio.frames+frame)*4,std::span(buffer.data(),frames*4)) || !i.good(input))return fail(input.failure);
            for(unsigned n=0;n<frames;++n){auto bits=std::uint32_t(little(buffer,n*4,4));if(auto* integers=std::get_if<sample::IntegerPlanes>(&audio.pcm))(*integers)[channel][frame+n]=std::bit_cast<std::int32_t>(bits);
                else {const auto value=std::bit_cast<float>(bits);if(!std::isfinite(value) || (value==0 && std::signbit(value)))return fail(PresetError::Malformed);std::get<sample::FloatPlanes>(audio.pcm)[channel][frame+n]=value;}}
            frame+=frames;
        }
        auto source=input.source();auto identity=identifyAudio(audio,&source);if(!identity.status || !i.good(input))return fail(input.cancelled()?PresetError::Cancelled:PresetError::IO);
        if(identity.identity!=p.sample)return fail(PresetError::IdentityMismatch);if(!i.stable())return fail(PresetError::Conflict);return audio;
    }catch(...){i.system=ENOMEM;return fail(PresetError::IO);}
}
namespace {
// Version 1 stores no recording, file path, source geometry or captured state.
// The header and verified publication path are shared with complete presets.
constexpr std::string_view settingsMagic="MRBLSET1";
constexpr unsigned settingsBytes=8+64*12;
static_assert(plugin::parameterCount==64);
std::vector<std::uint8_t> encodeSettings(const PatchState& patch){
    std::vector<std::uint8_t> bytes(settingsBytes);
    auto out=std::as_writable_bytes(std::span(bytes));
    auto demo=patch.media.kind==ReferenceKind::FactoryDemo?findDemo(patch.media.location.view()):std::nullopt;
    put(out,0,unsigned(demo.value_or(Demo::Chord)),4);
    put(out,4,patch.hasSample?patch.slices.requested:16,4);
    unsigned offset=8;
    for(auto& p:plugin::parameters()){
        put(out,offset,p.id,4);
        put(out,offset+4,std::bit_cast<std::uint64_t>(patch.controls.values[*plugin::parameterIndex(p.id)]),8);
        offset+=12;
    }
    return bytes;
}
}
std::optional<PresetSettings> readSettings(std::string_view path,PresetOptions options){
    Destination destination;
    if(!destination.open(path))return {};
    Fd file{destination.file()};
    files::Info before{},after{};
    if(file.value<0 || files::fstat(file.value,&before) || !S_ISREG(before.st_mode) ||
       before.st_size!=portableHeaderBytes+settingsBytes)return {};
    Input input{file.value,0,portableHeaderBytes+settingsBytes,options,path};
    std::array<std::byte,portableHeaderBytes> header{};
    std::array<std::byte,settingsBytes> bytes{};
    if(!input.read(0,header) || !input.read(header.size(),bytes))return {};
    if(std::string_view(reinterpret_cast<const char*>(header.data()),8)!=settingsMagic ||
       little(header,8,4)!=1 || little(header,12,8)!=settingsBytes || little(header,20,8)!=0)return {};
    sample::ByteSource body{bytes.data(),bytes.size(),[](void* p,std::uint64_t at,std::span<std::byte> out) noexcept {
        std::copy_n(static_cast<std::byte*>(p)+at,out.size(),out.begin());return true;
    }};
    auto hash=hashFile(body),empty=hashFile({});
    if(!hash.status || !empty.status)return {};
    for(unsigned i=0;i<32;++i)
        if(header[28+i]!=std::byte(hash.digest[i]) || header[60+i]!=std::byte(empty.digest[i]))return {};
    if(files::fstatat(destination.directory.value,destination.leaf.c_str(),&after,AT_SYMLINK_NOFOLLOW) ||
       !destination.stable() || !sameFileVersion(before,after))return {};
    auto demo=little(bytes,0,4),count=little(bytes,4,4);
    if(demo>=demoLocations.size() || count<1 || count>64)return {};
    PresetSettings result{Demo(demo),unsigned(count)};
    std::uint64_t seen=0;
    for(unsigned offset=8;offset<bytes.size();offset+=12){
        auto id=plugin::ParamId(little(bytes,offset,4));
        auto index=plugin::parameterIndex(id);
        if(!index || (seen&(1ull<<*index)) ||
           !plugin::setParameter(result.controls,id,std::bit_cast<double>(little(bytes,offset+4,8))))return {};
        seen|=1ull<<*index;
    }
    return result;
}
PresetResult PortablePreset::save(std::string_view path,sample::Generation generation,
                                  std::optional<PresetDestination> authorized,PresetContent content){
    const bool settingsOnly=content==PresetContent::Settings;
    PresetResult result;result.path=path;
    struct Failure {};
    struct AssetLease {
        plugin::InstanceServices& assets;
        sample::Generation generation;
        ~AssetLease(){if(generation)assets.releaseLease(generation);}
    } lease{assets,{}};
    Destination destination;Fd authorizedFile;
    struct Temporary {
        Destination& destination;Fd file;std::string name;files::Info identity{};bool owned=false;
        ~Temporary(){files::Info named{};if(owned && files::fstatat(destination.directory.value,name.c_str(),&named,AT_SYMLINK_NOFOLLOW)==0 && sameFileIdentity(identity,named))files::unlinkat(destination.directory.value,name.c_str(),0);}
        bool intact()const{files::Info named{},held{};return owned && files::fstat(file.value,&held)==0 && files::fstatat(destination.directory.value,name.c_str(),&named,AT_SYMLINK_NOFOLLOW)==0 && sameFileIdentity(identity,held) && sameFileIdentity(identity,named);}
    } temporary{destination};
    bool exchanged=false;
    auto fail=[&](PresetError error,int system=0){result.error=error;result.systemError=system;throw Failure{};};
    auto cancellation=[&]{if(options.cancelled && options.cancelled(options.context))fail(PresetError::Cancelled);};
    auto point=[&](PresetStage stage,std::uint64_t units=0){if(options.checkpoint){auto e=options.checkpoint(options.context,stage,result.path,units);if(e)fail(PresetError::IO,e);}cancellation();};
    auto contained=[&]{if(!destination.stable())fail(PresetError::Conflict);};
    auto rollback=[&]{
        if(!exchanged)return;files::Info named{};
        if(files::fstatat(destination.directory.value,destination.leaf.c_str(),&named,AT_SYMLINK_NOFOLLOW)==0 && sameFileIdentity(named,temporary.identity) &&
           files::publish(destination.directory.value,temporary.name,destination.leaf,true)==0){
            exchanged=false;temporary.owned=true;result.retainedBackup.clear();files::fsync(destination.directory.value);
        }else result.retainedBackup=destination.parent+"/"+temporary.name;
    };
    try {
        cancellation();if(!destination.open(path))fail(PresetError::InvalidDestination,errno);result.path=destination.path;
        auto current=[&](bool afterExchange=false)->std::optional<PresetDestination>{
            Fd existing;existing.value=files::openat(destination.directory.value,(afterExchange?temporary.name:destination.leaf).c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
            if(existing.value<0)return {};auto identity=inspect(existing.value,options,result.path);cancellation();
            files::Info named{};if(!identity || files::fstatat(destination.directory.value,(afterExchange?temporary.name:destination.leaf).c_str(),&named,AT_SYMLINK_NOFOLLOW)!=0 || !identityMatches(named,*identity))return {};return identity;
        };
        files::Info prior{};bool exists=files::fstatat(destination.directory.value,destination.leaf.c_str(),&prior,AT_SYMLINK_NOFOLLOW)==0;
        if(!exists && errno!=ENOENT)fail(PresetError::IO,errno);
        if(exists && !authorized)fail(PresetError::Conflict);
        if(authorized){
            // Keep the authorized old inode open through exchange and cleanup;
            // deletion/recreation cannot recycle its inode into our token.
            authorizedFile.value=destination.file();auto present=authorizedFile.value>=0?inspect(authorizedFile.value,options,result.path):std::nullopt;cancellation();
            files::Info named{};
            if(!present || *present!=*authorized || files::fstat(authorizedFile.value,&prior)!=0 || files::fstatat(destination.directory.value,destination.leaf.c_str(),&named,AT_SYMLINK_NOFOLLOW)!=0 || !sameFileVersion(prior,named))fail(PresetError::Conflict);
        }
        auto patch=std::make_unique<PatchState>();
        if(!coordinator.saveValues(*patch))fail(PresetError::Busy);
        const sample::SampleAsset* asset=nullptr;
        if(!settingsOnly){
            if(!patch->hasSample || !assets.acquireLease(generation))fail(PresetError::NoSample);
            lease.generation=generation;
            asset=assets.borrowLeased(generation);
            if(!asset || asset->identity!=patch->sample)fail(PresetError::NoSample);
        }
        if(authorized){
            // Overwrite authorization does not turn source audio into an export
            // destination. Saving also must not stale this instance's unchanged
            // host reference to a currently loaded portable source.
            if(authorized->hash==patch->provenance.originalFile && authorized->bytes==patch->provenance.originalBytes)fail(PresetError::SourceProtected);
            std::string currentPath;
            if(patch->media.kind==ReferenceKind::ExternalFile || patch->media.kind==ReferenceKind::PortablePayload)currentPath=patch->media.location.view();
            else if(patch->media.kind==ReferenceKind::ProjectRelative && ProjectDirectory::validRelative(patch->media.location.view()))currentPath=std::string(patch->media.rootHint.view())+"/"+std::string(patch->media.location.view());
            files::Info currentSource{};
            if(!currentPath.empty() && files::status(currentPath.c_str(),&currentSource)==0 && sameFileIdentity(prior,currentSource))fail(PresetError::SourceProtected);
        }
        std::vector<std::uint8_t> manifest;
        if(settingsOnly){
            manifest=encodeSettings(*patch);
        }else{
            // The file manifest refers to itself; the concrete complete-file digest
            // is filled only when reading this file, never recursively in this hash.
            patch->media={};patch->media.kind=ReferenceKind::PortablePayload;patch->media.location.set(portableSelfLocation);patch->media.playable=patch->sample;
            patch->media.storage=std::holds_alternative<sample::IntegerPlanes>(asset->pcm)?Storage::Int32Pcm:Storage::Float32Pcm;
            patch->media.payloadBytes=patch->sample.frames*unsigned(patch->sample.layout)*4;patch->media.payloadOffset=1;
            manifest.resize(maxPayloadBytes+stateHeaderBytes);auto encoded=encodeState(*patch,manifest);
            if(encoded.error!=StateError::None || encoded.size>manifestLimit)fail(PresetError::Malformed);
            patch->media.payloadOffset=92+encoded.size;encoded=encodeState(*patch,manifest);if(encoded.error!=StateError::None || encoded.size>manifestLimit)fail(PresetError::Malformed);manifest.resize(encoded.size);
        }
        struct Payload {
            const sample::SampleAsset* asset;PresetOptions options;
            sample::ByteSource source(){return {this,asset?asset->identity.frames*unsigned(asset->identity.layout)*4:0,
                [](void* p,std::uint64_t at,std::span<std::byte> out)noexcept{
                    auto& payload=*static_cast<Payload*>(p);const auto frames=payload.asset->identity.frames;
                    for(auto& byte:out){const auto channel=(at/4)/frames,frame=(at/4)%frames;std::uint32_t bits;
                        if(auto* pcm=std::get_if<sample::IntegerPlanes>(&payload.asset->pcm))bits=std::uint32_t((*pcm)[channel][frame]);else bits=std::bit_cast<std::uint32_t>(std::get<sample::FloatPlanes>(payload.asset->pcm)[channel][frame]);
                        byte=std::byte(bits>>(8*(at%4)));++at;}return true;
                },[](void* p)noexcept{auto& payload=*static_cast<Payload*>(p);return payload.options.cancelled && payload.options.cancelled(payload.options.context);}};}
        } payload{asset,options};auto pcm=payload.source();auto pcmHash=hashFile(pcm);cancellation();if(!pcmHash.status)fail(PresetError::IO);
        sample::ByteSource manifestSource{&manifest,manifest.size(),[](void* p,std::uint64_t at,std::span<std::byte> out)noexcept{auto& m=*static_cast<std::vector<std::uint8_t>*>(p);std::copy_n(reinterpret_cast<const std::byte*>(m.data()+at),out.size(),out.begin());return true;}};
        auto manifestHash=hashFile(manifestSource);if(!manifestHash.status)fail(PresetError::IO);
        std::array<std::byte,92> header{};const std::string_view magic=settingsOnly?settingsMagic:"MMUCPRE1";for(unsigned n=0;n<8;++n)header[n]=std::byte(magic[n]);put(header,8,1,4);put(header,12,manifest.size(),8);put(header,20,pcm.size,8);
        for(unsigned n=0;n<32;++n){header[28+n]=std::byte(manifestHash.digest[n]);header[60+n]=std::byte(pcmHash.digest[n]);}
        struct Complete {
            std::span<const std::byte> header;sample::ByteSource manifest,payload;
            sample::ByteSource source(){return {this,header.size()+manifest.size+payload.size,[](void* p,std::uint64_t at,std::span<std::byte> out)noexcept{
                auto& c=*static_cast<Complete*>(p);while(!out.empty()){
                    std::size_t amount=0;
                    if(at<c.header.size()){amount=std::min<std::uint64_t>(out.size(),c.header.size()-at);std::copy_n(c.header.data()+at,amount,out.begin());}
                    else if(at<c.header.size()+c.manifest.size){const auto offset=at-c.header.size();amount=std::min<std::uint64_t>(out.size(),c.manifest.size-offset);if(!c.manifest.read(offset,out.first(amount)))return false;}
                    else {const auto offset=at-c.header.size()-c.manifest.size;amount=std::min<std::uint64_t>(out.size(),c.payload.size-offset);if(!c.payload.read(offset,out.first(amount)))return false;}
                    at+=amount;out=out.subspan(amount);
                }return true;
            },[](void* p)noexcept{return static_cast<Complete*>(p)->payload.cancelled();}};}
        } complete{header,manifestSource,pcm};auto input=complete.source();auto expected=hashFile(input);cancellation();if(!expected.status)fail(PresetError::IO);
        point(PresetStage::Create);contained();
        for(unsigned attempt=0;attempt<32;++attempt){std::array<std::uint8_t,16> random{};platform::randomBytes(random.data(),random.size());temporary.name=".tmp-";for(auto b:random){temporary.name+="0123456789abcdef"[b>>4];temporary.name+="0123456789abcdef"[b&15];}
            temporary.file.value=files::openat(destination.directory.value,temporary.name.c_str(),O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(temporary.file.value>=0)break;if(errno!=EEXIST)fail(PresetError::IO,errno);}
        if(temporary.file.value<0 || files::fstat(temporary.file.value,&temporary.identity)!=0)fail(PresetError::IO,errno);temporary.owned=true;
        std::vector<std::byte> buffer(65536);
        for(std::uint64_t offset=0;offset<input.size;){point(PresetStage::Write,offset);contained();if(!temporary.intact())fail(PresetError::Conflict);
            const auto n=std::size_t(std::min<std::uint64_t>(buffer.size(),input.size-offset));if(!input.read(offset,std::span(buffer.data(),n))){cancellation();fail(PresetError::IO);}
            std::size_t written=0;while(written<n){auto count=files::write(temporary.file.value,buffer.data()+written,n-written);if(count<0 && errno==EINTR)continue;if(count<=0)fail(PresetError::IO,errno);written+=count;}offset+=n;}
        point(PresetStage::Verify);contained();auto verified=inspect(temporary.file.value,options,result.path);cancellation();
        if(!temporary.intact() || !verified || verified->hash!=expected.digest || verified->bytes!=expected.bytes)fail(PresetError::HashMismatch);
        point(PresetStage::FileSync);contained();if(!files::flush(temporary.file.value))fail(PresetError::IO,errno);result.fileSynced=true;
        point(PresetStage::Publish);contained();if(!temporary.intact())fail(PresetError::Conflict);
        // Recheck all bytes after the fault/race hook, then condition the final
        // replacement on the exact destination observed at confirmation.
        auto finalTemporary=inspect(temporary.file.value,options,result.path);cancellation();if(!finalTemporary || finalTemporary->hash!=expected.digest || finalTemporary->bytes!=expected.bytes)fail(PresetError::HashMismatch);
        if(authorized){
            if(!files::flush(authorizedFile.value))fail(PresetError::IO,errno);
            auto present=current();if(!present || *present!=*authorized)fail(PresetError::Conflict);
            point(PresetStage::Exchange);contained();
#ifdef _WIN32
            // Either file can become the replacement if rollback is needed.
            if(!files::retainIdentityOnly(temporary.file.value) ||
               !files::retainIdentityOnly(authorizedFile.value))fail(PresetError::IO,errno);
#endif
            if(files::publish(destination.directory.value,temporary.name,destination.leaf,true)!=0)fail(PresetError::IO,errno);
            temporary.owned=false;exchanged=true;result.published=true;result.retainedBackup=destination.parent+"/"+temporary.name;
            // An unsynchronized third party can race the precheck. Verify the
            // exchanged old inode and roll back before accepting such a swap.
            auto backup=current(true);if(!backup || backup->device!=authorized->device || backup->inode!=authorized->inode || backup->bytes!=authorized->bytes || backup->hash!=authorized->hash || backup->modifiedSeconds!=authorized->modifiedSeconds || backup->modifiedNanoseconds!=authorized->modifiedNanoseconds)fail(PresetError::Conflict);
        }else {
            if(files::publish(destination.directory.value,temporary.name,destination.leaf,false)!=0)fail(errno==EEXIST?PresetError::Conflict:PresetError::IO,errno);
            temporary.owned=false;result.published=true;
        }
        point(PresetStage::DirectorySync);contained();if(files::fsync(destination.directory.value)!=0)fail(PresetError::IO,errno);result.directorySynced=files::directoryFlushSupported;
        point(PresetStage::Commit);contained();auto published=current();files::Info named{};
        if(!published || published->hash!=expected.digest || published->bytes!=expected.bytes || files::fstatat(destination.directory.value,destination.leaf.c_str(),&named,AT_SYMLINK_NOFOLLOW)!=0 || !sameFileIdentity(named,temporary.identity))fail(PresetError::Conflict);
        {CommitScope commit(options.commit);if(!commit)fail(PresetError::Cancelled);result.committed=true;commit.accept();}
        if(exchanged){
            // The new destination is already durable. Cleanup is conditional on
            // the backup still being the authorized old file; otherwise retain it.
            try {
                if(options.checkpoint)result.cleanupError=options.checkpoint(options.context,PresetStage::Cleanup,result.path,0);
                if(!result.cleanupError && options.cancelled && options.cancelled(options.context))result.cleanupError=ECANCELED;
                if(!result.cleanupError){
                    Fd backup;backup.value=files::openat(destination.directory.value,temporary.name.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
                    auto identity=backup.value>=0?inspect(backup.value):std::nullopt;files::Info named{};
                    if(!identity || identity->device!=authorized->device || identity->inode!=authorized->inode || identity->bytes!=authorized->bytes || identity->hash!=authorized->hash ||
                       files::fstatat(destination.directory.value,temporary.name.c_str(),&named,AT_SYMLINK_NOFOLLOW)!=0 || !identityMatches(named,*identity) || !destination.stable())result.cleanupError=ESTALE;
                    else if(files::unlinkat(destination.directory.value,temporary.name.c_str(),0)!=0)result.cleanupError=errno;
                    else {result.retainedBackup.clear();if(files::fsync(destination.directory.value)!=0)result.cleanupError=errno;}
                }
            }catch(...){result.cleanupError=EIO;}
            exchanged=false;
        }
    }catch(const Failure&){rollback();}catch(...){result.error=PresetError::IO;result.systemError=ENOMEM;rollback();}
    return result;
}
PresetResult PortablePreset::load(std::string_view path){
    PresetResult result;result.path=path;sample::Generation generation;std::optional<SnapshotHandle> staged;
    auto fail=[&](PresetError e){result.error=e;if(generation){assets.cancelReady(generation);assets.reclaim();generation={};}if(staged){coordinator.cancelRestoration(*staged);staged.reset();}return result;};
    try {
        PortableReader reader(options);if(auto e=reader.open(path);e!=PresetError::None){result.systemError=reader.systemError();return fail(e);}
        if(assets.assetCount()>=2)return fail(PresetError::Busy);staged=coordinator.stageRestoration(*reader.patch());if(!staged)return fail(PresetError::Busy);
        struct Build {PortableReader& reader;PresetOptions options;PresetError failure=PresetError::None;} context{reader,options};
        const auto size=reader.patch()->sample.frames*unsigned(reader.patch()->sample.layout)*4;
        auto prepared=assets.prepare(size,size+16*1024*1024+4096,[](void* p)->std::unique_ptr<const sample::SampleAsset>{
            auto& c=*static_cast<Build*>(p);auto decoded=c.reader.decode();if(!decoded){c.failure=c.reader.error();return {};}
            sample::ByteSource cancellation{&c,0,nullptr,[](void* p)noexcept{auto& c=*static_cast<Build*>(p);return c.options.cancelled && c.options.cancelled(c.options.context);}};
            auto waveform=sample::buildWaveform(*decoded,cancellation,16*1024*1024);if(!waveform.status){c.failure=cancellation.cancelled()?PresetError::Cancelled:PresetError::IO;return {};}
            const auto& patch=*c.reader.patch();return std::make_unique<const sample::SampleAsset>(patch.sample,patch.provenance,std::move(decoded->pcm),std::move(waveform.points));
        },&context);
        if(!prepared)return fail(context.failure==PresetError::None?PresetError::Busy:context.failure);generation=*prepared;
        if(options.checkpoint){const auto e=options.checkpoint(options.context,PresetStage::Commit,path,0);if(e){result.systemError=e;return fail(PresetError::IO);}}
        if(options.cancelled && options.cancelled(options.context))return fail(PresetError::Cancelled);
        if(!reader.stable())return fail(PresetError::Conflict);
        CommitScope commit(options.commit);if(!commit)return fail(PresetError::Cancelled);
        if(!coordinator.commitRestoration(*staged,generation))return fail(PresetError::Busy);commit.accept();
        result.generation=generation;result.committed=true;generation={};staged.reset();return result;
    }catch(...){result.systemError=ENOMEM;return fail(PresetError::IO);}
}
}
