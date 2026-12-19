// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "sample/ImportService.h"
#include "EditorTelemetry.h"
#include "RuntimeDiagnostics.h"
#include "pluginterfaces/base/funknown.h"
#include <memory>
#include <string_view>
namespace marbls::plugin {
struct PatternStatus {state::Text<256> presetName;bool pending{},available{},workingChanged{};std::uint64_t revision{};};
struct TimingReport {TimingStats stats;Timebase timebase;std::uint64_t observed{},missedDeadlines{};bool samplesComplete{},deadlinePassed{};};
// Shared only after an explicit same-process SDK connection. The processor owns
// shutdown; view/controller references do not own audio runtime or worker lifetime.
class PluginSession {
public:
    explicit PluginSession(sample::ImportOptions={});
    ~PluginSession();
    std::uint64_t requestImport(std::string_view);
    std::uint64_t requestRelink(std::string_view);
    std::uint64_t requestMedia(sample::MediaOperation,std::string_view);
    enum class ProjectRecovery {Queued,Busy,Rejected};
    ProjectRecovery recoverProject(std::uint64_t restoreRequest,std::string_view root);
    bool confirmOverwrite(std::uint64_t,bool);
    bool cancelImport(std::uint64_t) noexcept;
    sample::ImportTelemetry importStatus() const;
    sample::SamplePreview preview() const;
    EditorTelemetry editorTelemetry() const;
    TimingReport timingReport() const; // Off audio; acceptance requires quiescence and a complete drain.
    void panic() noexcept;
    bool audition(unsigned);
    unsigned assetCount() const noexcept;
    state::Accepted edit(ParamId,double);
    state::Accepted setRegion(state::Region);
    state::Accepted setSliceCount(unsigned);
    state::Accepted moveBoundary(unsigned,std::uint64_t);
    state::Accepted capturePattern();
    state::Accepted resetToCapture();
    state::Accepted newPattern();
    PatternStatus patternStatus() const;
    ParameterValues currentControls() const;
    std::uint64_t stateChangeCount() const noexcept;
private:
    friend class Vst3Processor;
    struct Impl;std::unique_ptr<Impl> impl;
};
class IServiceProvider : public Steinberg::FUnknown {
public:
    virtual std::shared_ptr<PluginSession> session() const=0;
    static const Steinberg::FUID iid;
};
DECLARE_CLASS_IID(IServiceProvider,0x67D63AA0,0x0DE84BE3,0xBBBD5B29,0x6B220A21)
}
