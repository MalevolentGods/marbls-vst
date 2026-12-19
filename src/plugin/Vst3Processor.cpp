// SPDX-License-Identifier: AGPL-3.0-only
#include "Vst3Processor.h"
#include "PluginSessionInternal.h"
#ifdef __APPLE__
#include "LiveProject.h"
#endif
#include "PluginIds.h"
#include "SessionMessage.h"
#include "AutomationTimeline.h"
#include "StateStream.h"
#include "control/ClockBridge.h"
#include "control/BeatScheduler.h"
#include "dsp/SincReader.h"
#include "dsp/VoicePool.h"
#include "dsp/OutputStage.h"
#include "pluginterfaces/vst/vstspeaker.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "pluginterfaces/base/ibstream.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <cstring>
#include <chrono>
#include <thread>
namespace marbls::plugin {
using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
bool isLive(FUnknown* context){
    FUnknownPtr<IHostApplication> host(context);
    String128 name{};
    if(!host || host->getName(name)!=kResultOk)return false;
    name[127]=0;
    const std::u16string_view title(name);
    return title==u"Live" || title.starts_with(u"Ableton Live") || title.starts_with(u"Live ");
}
// Exercise the clipped and fractional interior paths before the first voice.
// Keep the scratch PCM and reader local to non-processing setup.
void warmSincReader(){
    constexpr unsigned frames=128,rate=48000;
    state::SampleIdentity id;
    id.layout=state::Layout::LeftRight;
    id.rate=rate;
    id.frames=frames;
    sample::IntegerPlanes planes;
    for(auto& channel:planes)channel.assign(frames,1<<26);
    const sample::SampleAsset scratch(id,{},std::move(planes));
    dsp::SincReader reader;
    // Exercise both the scalar boundary and the overlapping stereo
    // windows during setup, before the host starts its real-time clock.
    for(bool reverse:{false,true})for(double pitch:{-12.,0.,12.}){
        if(!reader.prepare(scratch,0,frames,reverse,rate,pitch))return;
        const auto boundary=reader.readFour(0);
        const auto interior=reader.readFour(40);
        [[maybe_unused]] volatile double sink=boundary[0][0]+interior[3][1];
    }
}

class CallbackTiming {
public:
    CallbackTiming(RuntimeDiagnostics& diagnostics,std::uint32_t frames,std::uint32_t rate,EntryKind kind) noexcept
        :diagnostics_(diagnostics),token_(diagnostics.begin(monotonicTicks(),frames,rate,kind)){}
    ~CallbackTiming(){diagnostics_.end(token_,monotonicTicks());}
private:
    RuntimeDiagnostics& diagnostics_;TimingToken token_;
};

// Live can change tempo inside a block but report the new tempo only at
// the next boundary. Elapsed beats must fit between the projections at
// the two rates, allowing half a sample for rounded host positions.
struct TransportBlock {
    TSamples sample{};
    double ppq{},step{};
    int32 frames{};

    bool continuesAtNewTempo(const ProcessContext& next,double newStep) const noexcept {
        if(!frames || step==newStep || next.projectTimeMusic<=ppq)return false;
        const double elapsed=next.projectTimeMusic-ppq;
        const double tolerance=.5*std::max(step,newStep);
        if(elapsed<frames*std::min(step,newStep)-tolerance ||
           elapsed>frames*std::max(step,newStep)+tolerance)return false;

        // A linear sample counter must agree too. Live instead expresses
        // project samples relative to beat zero at the current tempo.
        if(sample<=std::numeric_limits<TSamples>::max()-frames &&
           next.projectTimeSamples==sample+frames)return true;
        return std::abs(ppq-sample*step)<=.5*step &&
               std::abs(next.projectTimeMusic-next.projectTimeSamples*newStep)<=.5*newStep;
    }
};
}

static_assert(AutomationTimeline::capacity==state::eventCapacity);
static_assert(control::ClockBridge::midiCapacity==state::eventCapacity);
struct Vst3Processor::Runtime {
    InstanceServices& assets;state::StateCoordinator& coordinator;state::SafetyLatches& safety;
    state::SnapshotSlots<EditorTelemetry>& displaySlots;
    std::optional<state::SnapshotHandle> previousDisplay;
    std::uint64_t displaySequence{},renderedFrames{};
    EventObserver eventObserver;
    TransportBlock previousBlock;
    state::PatchState patch;control::ClockBridge bridge;control::EngineParameters engine;
    dsp::VoicePool voices;dsp::OutputStage output;sample::Generation current;
    std::array<bool,3> laneEnabled{};
    std::uint8_t rhythmTriggers{};
    unsigned triggerSource=0;
    // Consumed auditions still occupy their original journal entries until an
    // actual audio frame admits or rejects them. Zero-frame saves retain intent.
    struct PendingAudition {std::uint64_t revision;unsigned slice;};
    std::array<PendingAudition,state::commandCapacity> auditions{};unsigned auditionCount{};
    std::uint64_t processedRevision{};
    std::optional<state::AudioCommand> capturePending;
    std::uint64_t captureAfterTick{};
    std::array<sample::Generation,2> retiring{};
    AutomationTimeline timeline;std::uint64_t inputDropped{};
    bool live=false,padOutput=false;
    std::array<double,2> delayed{};
    // These fields are read directly from patch.controls at event admission.
    // Build the mask once per runtime, outside process().
    const std::uint64_t eventFields=[] {
        std::uint64_t mask=0;
        for(unsigned lane=0;lane<3;++lane)
            for(auto field:{LaneField::Position,LaneField::PositionAmount,LaneField::Transpose,
                            LaneField::PitchAmount,LaneField::Length,LaneField::LengthAmount,
                            LaneField::Direction,LaneField::ReverseAmount,LaneField::Polyphony})
                mask|=std::uint64_t(1)<<*parameterIndex(*laneParameter(lane,field));
        return mask;
    }();
    std::atomic<uint32> reportedLatency{0},maximumTail{0};
    unsigned rate=48000;int32 sampleSize=kSample32,maximumFrames{};
    bool contextUnavailable{},prepared{},active{},processing{},fault{},wasPlaying{},panicSuspended{},bypass{},resetDeferred{},bypassResume{};
    Runtime(InstanceServices& a,state::StateCoordinator& c,state::SafetyLatches& s,state::SnapshotSlots<EditorTelemetry>& d,const state::PatchState& initial)
        :assets(a),coordinator(c),safety(s),displaySlots(d),patch(initial){updateControls();}
    void publishDisplay() noexcept {
        EditorTelemetry value;if(displaySequence!=UINT64_MAX)++displaySequence;
        value.sequence=displaySequence;value.generation=current;value.region=patch.region;value.slices=patch.slices;
        value.completedRevision=patch.completedRevision;value.controls=patch.controls;
        value.playheadCount=voices.playheads(value.playheads);value.overloads=inputDropped+std::min(UINT64_MAX-inputDropped,voices.overloads());value.midiVoices=voices.midiCount();
        value.outputLimited=output.saturationObserved();value.nonFiniteOutput=output.nonfiniteObserved();
        value.clockBacklog=bridge.pendingMidi();value.maximumClockLateness=bridge.maximumMidiLateness();value.hostRate=rate;
        value.playing=wasPlaying;value.suspended=panicSuspended;value.fault=fault;value.unsupportedContext=contextUnavailable;
        if(previousDisplay)displaySlots.discard(*previousDisplay);
        previousDisplay=displaySlots.publish(value);
    }
    double value(ParameterId id) const noexcept{return patch.controls.values[*parameterIndex(static_cast<ParamId>(id))];}
    bool advancesHost(bool playing) const noexcept {
        return playing && !panicSuspended && value(ParameterId::Bypass)==0 && value(ParameterId::TriggerSource)==0;
    }
    bool advancesCapture(bool playing) const noexcept {
        return playing && !panicSuspended && value(ParameterId::Bypass)==0;
    }
    void updateControls(std::uint64_t changed=UINT64_MAX) noexcept {
        if(!(changed&~eventFields))return;
        const auto source=unsigned(value(ParameterId::TriggerSource));
        if(source!=triggerSource){release();triggerSource=source;if(!panicSuspended && (source || wasPlaying))startHost(value(ParameterId::RestartMode)==0);}
        engine.rate=value(ParameterId::Rate);engine.range=int(value(ParameterId::ClockRange));engine.model=int(value(ParameterId::RhythmModel));
        engine.bias=value(ParameterId::RhythmBias);engine.jitter=value(ParameterId::Jitter);engine.deja=value(ParameterId::DejaVu);
        engine.length=int(value(ParameterId::LoopLength));engine.tDeja=int(value(ParameterId::RhythmMemory));engine.xDeja=int(value(ParameterId::XMemory));
        engine.spread=value(ParameterId::Spread);engine.xBias=value(ParameterId::XBias);engine.steps=value(ParameterId::Steps);
        engine.xRange=int(value(ParameterId::XRange));engine.diversity=int(value(ParameterId::Diversity));engine.scale=int(value(ParameterId::Scale));engine.xClock=int(value(ParameterId::XClock));
        if(changed&(std::uint64_t(1)<<*parameterIndex(static_cast<ParamId>(ParameterId::OutputDb))))output.setGainDb(value(ParameterId::OutputDb));
        for(unsigned lane=0;lane<3;++lane){
            auto laneValue=[&](LaneField field){return patch.controls.values[*parameterIndex(*laneParameter(lane,field))];};
            const bool enabled=laneValue(LaneField::Enabled)!=0;
            if(laneEnabled[lane] && !enabled)voices.releaseLane(lane,value(ParameterId::FadeOutMs));
            laneEnabled[lane]=enabled;
            const auto gainPan=(std::uint64_t(1)<<*parameterIndex(*laneParameter(lane,LaneField::LevelDb)))|
                (std::uint64_t(1)<<*parameterIndex(*laneParameter(lane,LaneField::Pan)));
            if(changed&gainPan)voices.setLaneGainPan(lane,laneValue(LaneField::LevelDb),laneValue(LaneField::Pan));
        }
    }
    void startHost(bool repeatable) noexcept {
        bridge.start(repeatable);
        // A pending Capture must wait on the new clock's first complete group,
        // never on a native-tick ordinal from before the restart.
        if(capturePending)captureAfterTick=5;
        control::BeatScheduler::restart(patch.working.beat,patch.captured.present?patch.captured.beatRestart:patch.working.initialBeat,repeatable);
    }
    void release() noexcept {voices.releaseAll(value(ParameterId::FadeOutMs));bridge.stop();control::BeatScheduler::stop(patch.working.beat);bypassResume=false;}
    void acknowledge() noexcept {
        for(auto& generation:retiring)if(generation && !voices.references(generation)){assets.acknowledgeRetired(generation);generation={};}
    }
    void clearTransient() noexcept {delayed={};previousBlock={};voices.clear();bridge.stop();control::BeatScheduler::stop(patch.working.beat);wasPlaying=false;panicSuspended=bypassResume=false;acknowledge();publishDisplay();}
    void complete() noexcept {
        auto endpoints=patch.working.bridge.automationEndpoints;timeline.saveEndpoints(patch.controls,endpoints);
        if(prepared)patch.working.bridge=bridge.clock();
        patch.working.bridge.automationEndpoints=endpoints;
        patch.acceptedRevision=patch.completedRevision;patch.working.completedRevision=patch.completedRevision;
        patch.pendingIntentCount=0;patch.pendingIntents={};coordinator.publishCompleted(patch,prepared?&bridge:nullptr);
        publishDisplay();
    }
    bool finishCapture() noexcept {
        if(!capturePending)return true;
        if(!patch.hasSample)return false;
        auto& captured=patch.captured;captured.present=true;captured.sample=patch.sample;captured.region=patch.region;captured.slices=patch.slices;
        captured.beatRestart=patch.working.beat.random;captured.controls=patch.controls;captured.seedSequence=patch.working.seedSequence;
        captured.actionOrdinal=patch.working.actionOrdinal;captured.latestSeed=patch.working.latestSeed;captured.factoryScales=patch.factoryScales;
        captured.revision=capturePending->command.revision;
        // Freeze the exact five-tick boundary even if working state advances
        // further before this block publishes both native engines.
        if(!bridge.captureRestart())return false;
        processedRevision=captured.revision;coordinator.releaseAudioCommand(*capturePending);capturePending.reset();
        patch.completedRevision=auditionCount?auditions[0].revision-1:processedRevision;return true;
    }
    bool restore(bool playing) noexcept {
        if(!coordinator.restorationPending())return true;
        if(capturePending){coordinator.releaseAudioCommand(*capturePending);capturePending.reset();}
        state::AudioRestoration loaded;if(!coordinator.takeRestoration(loaded))return false;
        // Only prevalidated engine values and immutable PCM reach this boundary.
        // Clearing old voices before acknowledgement makes silent recovery exact.
        previousBlock={};voices.clear();bridge.stop();auditionCount=0;acknowledge();
        if(current){assets.retire(current);assets.acknowledgeRetired(current);current={};}
        if(loaded.generation){if(!assets.activate(loaded.generation))return false;current=loaded.generation;}
        patch=*loaded.patch;processedRevision=patch.completedRevision;
        if(!bridge.setRestart(*loaded.restartEngine))return false;
        if(patch.working.bridge.hostRate==rate){
            control::BridgeContinuation continuation;continuation.engine=*loaded.workingEngine;continuation.clock=patch.working.bridge;
            if(!bridge.resume(continuation))return false;
        }else if(!bridge.resetWorking(*loaded.workingEngine))return false;
        wasPlaying=playing && bridge.clock().contextValid;panicSuspended=resetDeferred=fault=bypassResume=false;
        bypass=value(ParameterId::Bypass)!=0;triggerSource=unsigned(value(ParameterId::TriggerSource));updateControls();
        return true;
    }
    bool relink(sample::Generation next) noexcept {
        if(!assets.activate(next))return false;const auto* replacement=assets.borrow(next);
        if(!replacement || replacement->identity!=patch.sample)return false;
        if(current){
            const auto* old=assets.borrow(current);
            if(!old || old->identity!=replacement->identity || !voices.relinkGeneration(current,next,*replacement))return false;
            assets.retire(current);assets.acknowledgeRetired(current);
        }
        current=next;return true;
    }
    bool commands(bool playing) noexcept {
        state::AudioCommand reset;
        if(coordinator.takeSafetyReset(reset)){
            release();auditionCount=0;
            if(capturePending){coordinator.releaseAudioCommand(*capturePending);capturePending.reset();}
            if(!reset.target){resetDeferred=true;return true;}
            if(!reset.workingEngine || !reset.restartEngine)return false;
            // Reset can precede an accepted replacement's ordinary handoff. Its
            // patch uses that latest sample; drain that handoff below as needed.
            patch=*reset.target;processedRevision=reset.command.revision;panicSuspended=false;resetDeferred=false;
            const bool okay=bridge.setRestart(*reset.restartEngine) && bridge.resetWorking(*reset.workingEngine);
            coordinator.releaseAudioCommand(reset);if(!okay)return false;
            if(playing)startHost(false);updateControls();
        }
        if(resetDeferred)return true;
        // Suspended generation has no future boundary to wait for. Capture its
        // latest complete engine state before draining later edits in order.
        if(capturePending){if(advancesCapture(playing))return true;if(!finishCapture())return false;}
        state::AudioCommand item;
        for(unsigned count=0;count<state::commandCapacity && coordinator.takeAudioCommand(item);++count){
            bool okay=true;const auto& command=item.command;
            if(command.revision<=patch.supersededRevision){
                // A replacement owns an asset-generation handoff even when its
                // working edits were superseded by Reset.
                if(command.kind==state::CommandKind::ReplaceAsset){
                    if(!assets.activate(command.target)){coordinator.releaseAudioCommand(item);return false;}
                    if(current){voices.releaseGeneration(current,value(ParameterId::FadeOutMs));assets.retire(current);retiring[current.slot]=current;}
                    current=command.target;
                }else if(command.kind==state::CommandKind::RelinkAsset){
                    if(command.target && !relink(command.target)){coordinator.releaseAudioCommand(item);return false;}
                }
                coordinator.releaseAudioCommand(item);continue;
            }
            if(item.foldedOnRestore || command.kind==state::CommandKind::Cancelled){
                // The restored mirror already contains these accepted values.
            }else if(command.kind==state::CommandKind::Capture){
                if(item.replayPrefix){
                    if(!item.target || !item.workingEngine)return false;
                    patch.controls=item.target->controls;patch.region=item.target->region;patch.slices=item.target->slices;patch.working=item.target->working;
                    control::BridgeContinuation continuation;continuation.engine=*item.workingEngine;continuation.clock=patch.working.bridge;
                    if(continuation.clock.hostRate==rate){if(!bridge.resume(continuation))return false;}
                    else if(!bridge.resetWorking(continuation.engine))return false;updateControls();
                }
                capturePending=item;captureAfterTick=bridge.clock().nativeTick+(5-bridge.clock().partialCount);
                if(advancesCapture(playing))break;if(!finishCapture())return false;continue;
            }else if(command.kind==state::CommandKind::CaptureComplete){
                okay=item.target && item.restartEngine && item.target->sample==patch.sample;
                if(okay){patch.captured=item.target->captured;okay=bridge.setRestart(*item.restartEngine);}
            }else if(command.kind==state::CommandKind::Reset){
                okay=item.target && item.workingEngine && item.restartEngine && item.target->sample==patch.sample;
                if(okay){release();auditionCount=0;patch=*item.target;
                    okay=bridge.setRestart(*item.restartEngine) && bridge.resetWorking(*item.workingEngine);
                    if(okay && playing)startHost(false);
                }
            }else if(command.kind==state::CommandKind::NewPattern){
                okay=item.target && item.workingEngine && item.restartEngine && item.target->sample==patch.sample;
                if(okay){
                    release();auditionCount=0;
                    const auto& working=item.target->working;
                    patch.working.engine=working.engine;patch.working.bridge=working.bridge;patch.working.beat=working.beat;
                    patch.working.seedSequence=working.seedSequence;patch.working.actionOrdinal=working.actionOrdinal;patch.working.latestSeed=working.latestSeed;
                    if(!patch.captured.present){patch.working.initialRestart=working.initialRestart;patch.working.initialBeat=working.initialBeat;}
                    // A Capture ahead of this action may have completed after
                    // the coordinator prepared the seed. Keep that live capture
                    // and its restart engine, not the earlier target's copy.
                    if(!patch.captured.present)okay=bridge.setRestart(*item.restartEngine);
                    okay=okay && bridge.resetWorking(*item.workingEngine);
                    if(okay && playing)startHost(false);
                }
            }else if(command.kind==state::CommandKind::InstallPatch){
                // Apply a settings bank in one block without replacing the live
                // generator, Capture, sample generation or in-flight voice extents.
                okay=item.target && item.target->sample==patch.sample;
                if(okay){
                    patch.controls=item.target->controls;
                    patch.presetName=item.target->presetName;
                    patch.region=item.target->region;
                    patch.slices=item.target->slices;
                }
            }else if(command.kind==state::CommandKind::RelinkAsset){
                okay=item.target && item.target->sample==patch.sample && (!command.target || relink(command.target));
                if(okay)patch.media=item.target->media;
            }else if(command.kind==state::CommandKind::ReplaceAsset){
                if(!item.target || !item.restartEngine || !assets.activate(command.target))okay=false;
                else {
                    if(current){voices.releaseGeneration(current,value(ParameterId::FadeOutMs));assets.retire(current);retiring[current.slot]=current;}
                    current=command.target;patch=*item.target;okay=bridge.setRestart(*item.restartEngine);startHost(true);
                }
            }else if(command.kind==state::CommandKind::SetParameter)okay=setParameter(patch.controls,command.parameter,command.value);
            else if(command.kind==state::CommandKind::SetRegion || command.kind==state::CommandKind::SetSlices){
                okay=item.target && item.target->sample==patch.sample;
                if(okay){patch.region=item.target->region;patch.slices=item.target->slices;}
            }else if(command.kind==state::CommandKind::Audition){
                okay=auditionCount<auditions.size() && std::isfinite(command.value) && command.value>=0 && command.value<64 && std::floor(command.value)==command.value;
                if(okay)auditions[auditionCount++]={command.revision,static_cast<unsigned>(command.value)};
            }
            else okay=false; // Full capture/restore actions have their later task gates.
            coordinator.releaseAudioCommand(item);if(!okay)return false;
            processedRevision=command.revision;
            patch.pendingIntentCount=0;patch.pendingIntents={};updateControls();
        }
        patch.completedRevision=auditionCount?auditions[0].revision-1:processedRevision;
        acknowledge();return true;
    }
    void audition(bool playing) noexcept {
        if(!auditionCount)return;
        if(!bypass && !panicSuspended && !fault && current)if(const auto* asset=assets.borrow(current)){
            for(unsigned i=0;i<auditionCount;++i)if(auto event=control::auditionEvent(patch,current,auditions[i].slice,{playing,voices.midiCount()}))
                voices.start(*asset,*event,rate);
        }
        auditionCount=0;patch.completedRevision=processedRevision;
    }
    void silence(ProcessData& data) noexcept {
        delayed={};
        const auto frames=std::clamp(data.numSamples,0,maximumFrames);
        if(data.numOutputs<=0 || !data.outputs)return;auto& out=data.outputs[0];out.silenceFlags=3;
        const auto count=std::clamp(out.numChannels,0,2);
        for(int channel=0;channel<count;++channel){
            if(sampleSize==kSample32){if(out.channelBuffers32 && out.channelBuffers32[channel])std::fill_n(out.channelBuffers32[channel],frames,0.f);}
            else if(out.channelBuffers64 && out.channelBuffers64[channel])std::fill_n(out.channelBuffers64[channel],frames,0.);
        }
    }
    static void trigger(void* context,const control::ControlDelivery& delivery) noexcept {
        auto& r=*static_cast<Runtime*>(context);
        if(r.triggerSource){
            if(!r.current)return;const auto* asset=r.assets.borrow(r.current);if(!asset)return;
            std::array<double,3> x{delivery.frame.volts[0],delivery.frame.volts[1],delivery.frame.volts[2]};
            for(unsigned lane=0;lane<3;++lane)if(delivery.midiMask&(1u<<lane))
                if(auto event=control::mapEvent(r.patch,r.current,lane,x,delivery.velocity[lane])){
                    event->source=control::EventSource::Midi;event->dueSample=delivery.frame.dueSample;event->ordinal=delivery.frame.ordinal;
                    const auto admitted=r.voices.start(*asset,*event,r.rate);
                    if(r.eventObserver.observe)r.eventObserver.observe(r.eventObserver.context,{*event,r.renderedFrames,admitted});
                }
            return;
        }
        for(unsigned lane=0;lane<3;++lane){
            r.patch.working.beat.latestX[lane]=delivery.frame.volts[lane];
            if(delivery.rising[lane] && r.patch.controls.values[*parameterIndex(0x30c+lane*0x20)]==0)
                r.rhythmTriggers|=std::uint8_t(1u<<lane);
        }
    }
    void playTriggers(std::uint8_t mask) noexcept {
        if(!current)return;const auto* asset=assets.borrow(current);if(!asset)return;
        for(unsigned lane=0;lane<3;++lane)if(mask&(1u<<lane))
            if(auto event=control::mapDefaultEvent(patch,current,lane,patch.working.beat.latestX)){
                event->dueSample=bridge.clock().hostSample-1;const auto admitted=voices.start(*asset,*event,rate);
                if(eventObserver.observe)eventObserver.observe(eventObserver.context,{*event,renderedFrames,admitted});
            }
    }
    static double hostPpq(const ProcessContext& context,int frame,double step) noexcept {
        const long double position=static_cast<long double>(context.projectTimeMusic)+static_cast<long double>(frame)*step;
        if((context.state&ProcessContext::kCycleActive) && (context.state&ProcessContext::kCycleValid) &&
           std::isfinite(context.cycleStartMusic) && std::isfinite(context.cycleEndMusic) && context.cycleEndMusic>context.cycleStartMusic){
            const long double length=static_cast<long double>(context.cycleEndMusic)-context.cycleStartMusic;
            // Snap only floating-point noise around a cycle edge (far less than
            // one host sample). This avoids a near-end remainder delaying a wrap
            // by one sample when the same timeline is partitioned differently.
            const long double epsilon=std::min(length*1e-7L,static_cast<long double>(step)*1e-7L);
            if(position>=context.cycleEndMusic-epsilon){
                auto remainder=std::fmod(position-context.cycleStartMusic,length);
                if(remainder<=epsilon || length-remainder<=epsilon)remainder=0;
                return static_cast<double>(context.cycleStartMusic+remainder);
            }
        }
        return static_cast<double>(position);
    }
    tresult process(ProcessData& data) {
        // Live flushes edits after setProcessing(false) while still active.
        // Only a zero-frame notification can run in that state.
        if(!prepared || !active || (!processing && data.numSamples!=0) || (fault && !coordinator.restorationPending()) || data.numSamples<0 || data.numSamples>maximumFrames ||
           data.symbolicSampleSize!=sampleSize || data.numInputs!=0 || data.numOutputs<0 || data.numOutputs>1){
            fault=true;release();silence(data);publishDisplay();return kInvalidArgument;
        }
        // VST3 permits a zero-channel bus for a parameter flush. Let the
        // zero-frame path drain commands and automation without reading audio.
        const bool hasBuffers=data.numOutputs==1 && data.outputs &&
            (data.numSamples!=0 || data.outputs[0].numChannels!=0);
        if(hasBuffers){auto& out=data.outputs[0];
            if(out.numChannels!=2){fault=true;release();silence(data);publishDisplay();return kInvalidArgument;}
            const bool pointers=sampleSize==kSample32?out.channelBuffers32 && out.channelBuffers32[0] && out.channelBuffers32[1]:
                out.channelBuffers64 && out.channelBuffers64[0] && out.channelBuffers64[1];
            if(!pointers){fault=true;release();silence(data);publishDisplay();return kInvalidArgument;}
        }
        auto* context=data.processContext;
        const bool contextValid=context && (context->state&ProcessContext::kProjectTimeMusicValid) && (context->state&ProcessContext::kTempoValid) &&
            std::isfinite(context->projectTimeMusic) && std::abs(context->projectTimeMusic)<=1e12 && std::isfinite(context->tempo) && context->tempo>0 && context->sampleRate==rate;
        const bool playing=processing && contextValid && (context->state&ProcessContext::kPlaying);
        if(!restore(playing)){fault=true;release();silence(data);publishDisplay();return kResultFalse;}
        const bool safetyTransition=safety.take()!=0;
        if(safetyTransition){release();panicSuspended=true;}
        if(!commands(playing)){fault=true;release();silence(data);publishDisplay();return kResultFalse;}
        if(resetDeferred){silence(data);return kResultOk;}
        const double beatsPerSample=contextValid?context->tempo/(60.*rate):0;
        const bool stoppedTransition=!playing && wasPlaying;
        if((data.numSamples && hasBuffers) || contextValid){
            if(playing && !wasPlaying && !safetyTransition){panicSuspended=false;startHost(value(ParameterId::RestartMode)==0);}
            if(!playing && wasPlaying)release();wasPlaying=playing;
        }
        if(safetyTransition){release();panicSuspended=true;}
        if(!timeline.admit(data.inputParameterChanges,data.numSamples,AutomationTimeline::capacity-bridge.pendingMidi(),data.inputEvents)){
            fault=true;release();silence(data);publishDisplay();return kInvalidArgument;
        }
        inputDropped+=std::min(UINT64_MAX-inputDropped,timeline.dropped());
        timeline.begin(patch.controls,patch.working.bridge.automationEndpoints);
        if(!data.numSamples || !hasBuffers){const auto applied=timeline.apply(std::max(0,data.numSamples-1),patch.controls);
            if(applied.changed)updateControls(applied.changed);if(applied.bypassOn)release();
            if(contextValid || triggerSource)contextUnavailable=false;complete();return kResultOk;}
        data.outputs[0].silenceFlags=3;
        // Reconcile only the boundary prediction. Keep the next musical
        // grid point, queued hits and bridge phase; still check every wrap.
        if(playing && patch.working.beat.running && previousBlock.continuesAtNewTempo(*context,beatsPerSample))
            patch.working.beat.expectedPpq=context->projectTimeMusic;
        previousBlock=playing?TransportBlock{context->projectTimeSamples,context->projectTimeMusic,beatsPerSample,data.numSamples}:TransportBlock{};
        // A stopped host can keep submitting full buffers. Preserve the gain
        // ramp and publication boundary even when there is no sound to mix.
        if(!playing && !triggerSource && !timeline.used() && !capturePending && !auditionCount &&
           !voices.activeCount() && delayed[0]==0 && delayed[1]==0 && bypass==(value(ParameterId::Bypass)!=0)){
            bypassResume=false;contextUnavailable=!contextValid;
            silence(data);output.advanceSilence(data.numSamples);
            renderedFrames+=std::min<std::uint64_t>(UINT64_MAX-renderedFrames,data.numSamples);
            acknowledge();complete();return kResultOk;
        }
        for(int32 frame=0;frame<data.numSamples;++frame){
            const auto previousSource=triggerSource;
            const auto applied=timeline.apply(frame,patch.controls);if(applied.changed)updateControls(applied.changed);
            const bool nextBypass=value(ParameterId::Bypass)!=0;
            const bool resume=bypassResume;bypassResume=false;
            if(applied.bypassOn || nextBypass!=bypass)release();
            if(!nextBypass && playing && !panicSuspended && !applied.bypassOn && (resume || bypass))startHost(value(ParameterId::RestartMode)==0);
            if(applied.bypassOn && !nextBypass && playing)bypassResume=true;bypass=nextBypass;
            if(frame==0){if(applied.bypassOn){auditionCount=0;patch.completedRevision=processedRevision;}else audition(playing);}
            const double ppq=playing?hostPpq(*context,frame,beatsPerSample):0;
            if(playing && !panicSuspended && !nextBypass && !applied.bypassOn &&
               control::BeatScheduler::discontinuity(patch.working.beat,ppq,beatsPerSample)){
                release();startHost(value(ParameterId::RestartMode)==0);
            }
            if(advancesHost(playing) && !applied.bypassOn){
                rhythmTriggers=0;
                control::HostControlSample input;input.ppq=ppq;input.beatsPerSample=beatsPerSample;input.parameters=engine;
                if(!bridge.advance(input,{this,trigger})){fault=true;release();silence(data);publishDisplay();return kResultFalse;}
                const auto beatTriggers=control::BeatScheduler::advance(patch.working.beat,ppq,beatsPerSample,bridge.latency(),patch.controls);
                playTriggers(rhythmTriggers|beatTriggers);
            }
            const auto midi=timeline.midi().at(frame);
            const bool suppress=applied.bypassOn || nextBypass || previousSource!=triggerSource ||
                (frame==0 && (safetyTransition || stoppedTransition));
            if(triggerSource && !suppress){
                auto mask=midi.mask;for(unsigned lane=0;lane<3;++lane)if(!laneEnabled[lane])mask&=std::uint8_t(~(1u<<lane));
                if(mask && (panicSuspended || !bridge.clock().contextValid)){
                    panicSuspended=false;startHost(value(ParameterId::RestartMode)==0);
                }
                if(mask && !bridge.enqueueMidi(mask,midi.velocity))inputDropped+=inputDropped!=UINT64_MAX;
                if(!panicSuspended){
                    if(!bridge.clock().contextValid)startHost(value(ParameterId::RestartMode)==0);
                    control::HostControlSample input;input.midi=true;input.parameters=engine;
                    input.beatsPerSample=2./rate;input.ppq=bridge.clock().hostSample*input.beatsPerSample;
                    if(!bridge.advance(input,{this,trigger})){fault=true;release();silence(data);publishDisplay();return kResultFalse;}
                    if(playing){patch.working.beat.expectedPpq=ppq+beatsPerSample;patch.working.beat.running=true;}
                }
            }
            if(capturePending && !bridge.clock().partialCount && bridge.clock().nativeTick>=captureAfterTick){
                if(!finishCapture() || !commands(playing)){fault=true;release();silence(data);publishDisplay();return kResultFalse;}
                if(resetDeferred){silence(data);return kResultOk;}
            }
            contextUnavailable=!contextValid && !triggerSource;
            if(contextUnavailable)voices.releaseAll(0);
            auto mixed=voices.render();
            if(padOutput)std::swap(mixed,delayed);
            if(sampleSize==kSample32){auto result=output.process32(mixed);for(unsigned c=0;c<2;++c){data.outputs[0].channelBuffers32[c][frame]=result[c];if(result[c]!=0)data.outputs[0].silenceFlags&=~(uint64(1)<<c);}}
            else {auto result=output.process64(mixed);for(unsigned c=0;c<2;++c){data.outputs[0].channelBuffers64[c][frame]=result[c];if(result[c]!=0)data.outputs[0].silenceFlags&=~(uint64(1)<<c);}}
            if(renderedFrames!=UINT64_MAX)++renderedFrames;
        }
        acknowledge();complete();return kResultOk;
    }
};
Vst3Processor::Vst3Processor(sample::ImportOptions options):importOptions(options),shared(std::make_shared<PluginSession>(options)),registration(std::make_unique<SessionRegistration>(shared)),runtime(std::make_unique<Runtime>(shared->impl->assets,shared->impl->coordinator,shared->impl->safety,shared->impl->displaySlots,shared->impl->initial)){
    setControllerClass(FUID(controllerUid[0],controllerUid[1],controllerUid[2],controllerUid[3]));
    processContextRequirements.needTempo().needProjectTimeMusic().needTransportState().needCycleMusic();
}
Vst3Processor::~Vst3Processor(){runtime->clearTransient();shared->impl->shutdown();}
FUnknown* Vst3Processor::create(void*){try{return static_cast<IAudioProcessor*>(new Vst3Processor);}catch(...){return nullptr;}}
tresult PLUGIN_API Vst3Processor::initialize(FUnknown* context){try{
    auto result=AudioEffect::initialize(context);if(result!=kResultOk)return result;
    if(shared->impl->closing.load(std::memory_order_acquire)){
        // Hosts may reuse the same SDK object after terminate. Old views/services
        // remain closed; new workers, ownership tokens and runtime belong only
        // to this initialization. All construction/reclamation is off audio.
        auto next=std::make_shared<PluginSession>(importOptions);
        auto nextRuntime=std::make_unique<Runtime>(next->impl->assets,next->impl->coordinator,next->impl->safety,next->impl->displaySlots,next->impl->initial);
        auto nextRegistration=std::make_unique<SessionRegistration>(next);
        runtime=std::move(nextRuntime);registration=std::move(nextRegistration);shared=std::move(next);
    }
    runtime->live=isLive(context);
    runtime->timeline.setLiveOutput(runtime->live);
    addAudioOutput(STR16("Stereo Out"),SpeakerArr::kStereo);addEventInput(STR16("Notes"));return kResultOk;
}catch(...){AudioEffect::terminate();return kOutOfMemory;}}
tresult PLUGIN_API Vst3Processor::terminate(){registration->remove();runtime->clearTransient();runtime->active=runtime->processing=runtime->prepared=false;shared->impl->shutdown();return AudioEffect::terminate();}
tresult PLUGIN_API Vst3Processor::connect(IConnectionPoint* other){try{
    auto result=AudioEffect::connect(other);if(result==kResultOk)sendMessageID(sessionReady);return result;
}catch(...){return kResultFalse;}}
tresult PLUGIN_API Vst3Processor::notify(IMessage* message){try{
    if(message && message->getMessageID() && std::strcmp(message->getMessageID(),sessionRequest)==0){
        SessionToken connection{};if(!readSessionToken(message,connectionTokenKey,connection))return kInvalidArgument;
        return sendSession(*this,registration->token(),connection);
    }
    return AudioEffect::notify(message);
}catch(...){return kResultFalse;}}
tresult PLUGIN_API Vst3Processor::setBusArrangements(SpeakerArrangement* inputs,int32 numIns,SpeakerArrangement* outputs,int32 numOuts){
    if(numIns!=0 || numOuts!=1 || !outputs || outputs[0]!=SpeakerArr::kStereo)return kResultFalse;
    return AudioEffect::setBusArrangements(inputs,numIns,outputs,numOuts);
}
tresult PLUGIN_API Vst3Processor::canProcessSampleSize(int32 size){return size==kSample32 || size==kSample64?kResultTrue:kResultFalse;}
tresult PLUGIN_API Vst3Processor::setupProcessing(ProcessSetup& setup){try{
    if(runtime->processing || setup.maxSamplesPerBlock<1 || setup.maxSamplesPerBlock>65536 || canProcessSampleSize(setup.symbolicSampleSize)!=kResultTrue ||
       (setup.sampleRate!=44100 && setup.sampleRate!=48000 && setup.sampleRate!=88200 && setup.sampleRate!=96000 && setup.sampleRate!=176400 && setup.sampleRate!=192000) ||
       setup.processMode<kRealtime || setup.processMode>kOffline)return kInvalidArgument;
    warmSincReader();
    runtime->clearTransient();runtime->renderedFrames=0;runtime->rate=setup.sampleRate;runtime->sampleSize=setup.symbolicSampleSize;runtime->maximumFrames=setup.maxSamplesPerBlock;
    const bool bridgeReady=runtime->prepared?runtime->bridge.reconfigure(runtime->rate):runtime->bridge.prepare(runtime->rate,runtime->patch.working.latestSeed);
    runtime->prepared=bridgeReady && runtime->output.prepare(runtime->rate);runtime->fault=false;
    // Live can keep the device's latency compensation for offline exports.
    // Keep the actual and reported total at eight samples across 44.1/48 kHz.
    runtime->padOutput=runtime->live && runtime->rate==44100;
    runtime->reportedLatency.store(runtime->prepared?runtime->bridge.latency()+runtime->padOutput:0,std::memory_order_release);
    runtime->maximumTail.store(runtime->prepared?1200u*runtime->rate+runtime->reportedLatency.load():0,std::memory_order_release);
    return runtime->prepared?AudioEffect::setupProcessing(setup):kResultFalse;
}catch(...){runtime->prepared=false;return kResultFalse;}}
bool Vst3Processor::setEventObserver(EventObserver observer) noexcept {
    if(runtime->processing)return false;runtime->eventObserver=observer;return true;
}
tresult PLUGIN_API Vst3Processor::setActive(TBool active){if(!active)runtime->clearTransient();runtime->active=active;return AudioEffect::setActive(active);}
tresult PLUGIN_API Vst3Processor::setProcessing(TBool processing){
    CallbackTiming timing(shared->impl->diagnostics,0,runtime->rate,EntryKind::SetProcessing);
    if(processing && (!runtime->active || !runtime->prepared))return kNotInitialized;
    runtime->clearTransient();runtime->processing=processing;return kResultOk;
}
tresult PLUGIN_API Vst3Processor::process(ProcessData& data){
    CallbackTiming timing(shared->impl->diagnostics,static_cast<std::uint32_t>(data.numSamples),runtime->rate,EntryKind::Process);
    try{return runtime->process(data);}catch(...){runtime->fault=true;runtime->release();runtime->silence(data);runtime->publishDisplay();return kResultFalse;}
}
uint32 PLUGIN_API Vst3Processor::getLatencySamples(){return runtime->reportedLatency.load(std::memory_order_acquire);}
uint32 PLUGIN_API Vst3Processor::getTailSamples(){
    return runtime->coordinator.hasPlayableSource()?runtime->maximumTail.load(std::memory_order_acquire):0;
}
tresult PLUGIN_API Vst3Processor::getState(IBStream* stream){try{
    if(!stream)return kInvalidArgument;std::vector<std::uint8_t> bytes(state::maxPayloadBytes+state::stateHeaderBytes);
    auto encoded=shared->impl->coordinator.save(bytes);if(encoded.error!=state::StateError::None)return kResultFalse;
    std::size_t at=0;while(at<encoded.size){int32 written=0;auto count=static_cast<int32>(std::min<std::size_t>(65536,encoded.size-at));
        if(stream->write(bytes.data()+at,count,&written)!=kResultOk || written<=0 || written>count)return kResultFalse;at+=written;}
    return kResultOk;
}catch(...){return kResultFalse;}}
tresult PLUGIN_API Vst3Processor::setState(IBStream* stream){try{
    auto& services=*shared->impl;const auto started=services.importer.clockNow();
    const auto wallStart=std::chrono::steady_clock::now();
    auto expired=[&]{return services.importer.deadlineExpired(started) || std::chrono::steady_clock::now()-wallStart>=std::chrono::seconds(30);};
    if(!stream)return kInvalidArgument;
    // Admission serializes host loads and UI mutations, never processing. The
    // worker does not acquire this mutex, and readiness needs no audio callback.
    std::unique_lock admission(services.admission,std::try_to_lock);if(!admission.owns_lock() || services.closing.load(std::memory_order_acquire) || expired())return kResultFalse;
    auto patch=std::make_unique<state::PatchState>();
    if(!readStateStream(*stream,*patch,expired))return kResultFalse;
    const auto request=services.importer.requestRestoration(*patch,started);if(!request)return kResultFalse;services.wake.notify_one();
    for(;;){
        const auto progress=services.importer.telemetry();if(progress.request!=request)return kResultFalse;
        if(progress.stage==sample::ImportStage::Ready){
#ifdef __APPLE__
            pendingDocument.reset();
            if(runtime->live && patch->media.kind==state::ReferenceKind::ProjectRelative &&
               progress.availability==sample::MediaAvailability::Missing)
                pendingDocument=awaitLiveProject(shared,request);
#endif
            return kResultOk;
        }
        if(progress.stage==sample::ImportStage::Failed || progress.stage==sample::ImportStage::Cancelled || progress.stage==sample::ImportStage::TimedOut)return kResultFalse;
        if(expired()){
            // Cancellation and publication share the worker's admission lock.
            // If publication won the race, report that committed success.
            services.importer.cancel(request);services.wake.notify_one();
            return services.importer.telemetry().stage==sample::ImportStage::Ready?kResultOk:kResultFalse;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}catch(...){return kResultFalse;}}
}
