// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "StateCoordinator.h"
#include "CommitGate.h"
#include "plugin/InstanceServices.h"
#include "sample/Codecs.h"
#include <optional>
#include <string>
namespace marbls::state {
inline constexpr std::uint64_t portableHeaderBytes=92;
inline constexpr std::string_view portableSelfLocation="/MMUCS_PORTABLE_SELF";
enum class PresetError {None,InvalidDestination,NoSample,IO,Cancelled,Conflict,Malformed,Unsupported,HashMismatch,IdentityMismatch,Busy,SourceProtected};
enum class PresetStage {Read,Create,Write,Verify,FileSync,Publish,DirectorySync,Commit,Cleanup,Exchange};
struct PresetOptions {
    void* context=nullptr;
    int (*checkpoint)(void*,PresetStage,std::string_view,std::uint64_t)=nullptr;
    bool (*cancelled)(void*)=nullptr;
    CommitGate commit;
};
// A caller supplies this token only after explicit overwrite confirmation. It
// binds that authorization to the exact previously inspected destination.
struct PresetDestination {
    std::uint64_t device{},inode{},bytes{};
    std::int64_t modifiedSeconds{},modifiedNanoseconds{},changedSeconds{},changedNanoseconds{};
    Digest hash{};
    bool operator==(const PresetDestination&) const=default;
};
struct PresetResult {
    PresetError error=PresetError::None;
    int systemError=0;
    int cleanupError=0; // A durable save can succeed while retaining its recovery backup.
    std::string path,retainedBackup;
    bool published=false,fileSynced=false,directorySynced=false,committed=false;
    sample::Generation generation;
    explicit operator bool() const noexcept {return error==PresetError::None && committed;}
};
std::optional<PresetDestination> inspectPresetDestination(std::string_view path,PresetOptions={});
// Read-only descriptor owner shared by interactive loads and host restoration.
// Opening verifies the bounded container; decoding is invoked only inside a
// reserved InstanceServices builder so no third PCM generation can be created.
class PortableReader {
    struct Impl;std::unique_ptr<Impl> impl;
public:
    explicit PortableReader(PresetOptions={});
    ~PortableReader();
    PresetError open(std::string_view);
    const PatchState* patch() const noexcept;
    PresetError error() const noexcept;
    int systemError() const noexcept;
    bool stable() const noexcept;
    std::optional<sample::DecodedAudio> decode();
};
std::optional<PresetSettings> readSettings(std::string_view path,PresetOptions={});
enum class PresetContent { Complete, Settings };
class PortablePreset {
    plugin::InstanceServices& assets;
    StateCoordinator& coordinator;
    PresetOptions options;
public:
    PortablePreset(plugin::InstanceServices& a,StateCoordinator& c,PresetOptions o={}):assets(a),coordinator(c),options(o){}
    PresetResult save(std::string_view explicitPath,sample::Generation,std::optional<PresetDestination> authorizedOverwrite={},
                      PresetContent=PresetContent::Complete);
    PresetResult load(std::string_view path);
};
}
