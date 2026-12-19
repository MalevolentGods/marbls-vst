// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Codecs.h"
#include "SamplePreview.h"
#include "plugin/InstanceServices.h"
#include "state/StateCoordinator.h"
#include <memory>
#include <string>
#include <string_view>
namespace marbls::sample {
enum class ImportStage : std::uint8_t { Idle,Queued,Retirement,Open,Probe,Hash,Decode,Identity,Waveform,Verify,Publish,Ready,Cancelled,Failed,TimedOut,AwaitingOverwrite };
enum class MediaOperation : std::uint8_t {Replace,Relink,ProjectFolder,Collect,SavePortable,LoadPortable,Restore,Factory,LoadSettings,SaveSettings};
enum class ImportAllocation : std::uint8_t { Request,CodecScratch,Pcm,Waveform,Publication };
struct ImportHooks {
    void* context{};
    std::uint64_t (*nowNanoseconds)(void*) noexcept{};
    void (*checkpoint)(void*,ImportStage,std::uint64_t request,std::uint64_t progress) noexcept{};
    bool (*allowAllocation)(void*,ImportAllocation,std::uint64_t bytes) noexcept{};
};
struct ImportOptions {
    ImportHooks hooks;
    std::uint64_t timeoutNanoseconds=30000000000ull;
    std::uint64_t scratchLimit=128ull*1024*1024,waveformLimit=16ull*1024*1024;
    std::string (*libraryRoot)(){}; // Worker only, including headless restore.
    std::string (*projectRoot)(){}; // Explicit fallback for moved collections.
};
struct ImportTelemetry {
    std::uint64_t request{},elapsedNanoseconds{},hashedBytes{},decodedFrames{},maximumReadBytes{},waveformBytes{},codecScratchBytes{},peakAccountedBytes{};
    ImportStage stage=ImportStage::Idle;
    ImportStatus status;
    Generation generation;
    bool performancePassed=false;
    MediaAvailability availability=MediaAvailability::Empty;
    MediaOperation operation=MediaOperation::Replace;
    state::Text<4096> resultPath,retainedBackup;
    int cleanupError=0;
    std::uint64_t stateRevision=0;
};
// Control methods accept/cancel/poll only. The processor-owned worker calls work()
// and owns cleanup. Editor lifetime has no ownership of requests or prepared media.
class ImportService {
public:
    ImportService(plugin::InstanceServices&,state::StateCoordinator&,ImportOptions={});
    ~ImportService();
    ImportService(const ImportService&)=delete;
    ImportService& operator=(const ImportService&)=delete;
    std::uint64_t request(std::string_view path);
    std::uint64_t requestRelink(std::string_view path);
    std::uint64_t requestProjectFolder(std::string_view explicitRoot,bool automatic=false);
    std::uint64_t requestMedia(MediaOperation,std::string_view explicitPath);
    bool confirmOverwrite(std::uint64_t request,bool confirmed);
    // Host readiness requests carry the entry timestamp so parsing, validation,
    // queueing and all worker preparation share one deadline.
    std::uint64_t requestRestoration(const state::PatchState&,std::uint64_t started);
    std::uint64_t clockNow() const noexcept;
    bool deadlineExpired(std::uint64_t started) const noexcept;
    bool cancel(std::uint64_t request) noexcept;
    ImportTelemetry telemetry() const;
    SamplePreview preview() const;
    // Persistent notification sequence for successful interactive state changes.
    // Host restore and portable save do not dirty the current host patch.
    std::uint64_t stateChangeCount() const noexcept;
    // One pending job, or a bounded retirement check. Never called from audio/UI.
    bool work();
private:
    struct Impl;std::unique_ptr<Impl> impl;
};
// Independently testable storage ceilings; the full validator also checks duration.
std::optional<std::uint64_t> playableBytes(std::uint64_t frames,unsigned channels) noexcept;
ImportStatus validateImportSize(std::uint64_t sourceBytes,std::uint64_t frames,unsigned rate,unsigned channels) noexcept;
}
