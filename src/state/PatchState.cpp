// SPDX-License-Identifier: AGPL-3.0-only
#include "PatchState.h"
#include "PresetBank.h"
#include "control/BeatScheduler.h"
#include <algorithm>
#include <cmath>
#include <limits>
namespace marbls::state {
namespace {
bool archiveShape(const GeneratorArchive& value) noexcept {
    return value.version==1 && value.size<=value.bytes.size();
}
bool bridgeShape(const ClockBridgeState& value) noexcept {
    if(value.partialCount>=5 || value.delayHead>=32 || value.delayCount>32 ||
       !std::isfinite(value.hostRate) || value.hostRate<=0 ||
       !std::isfinite(value.tempo) || value.tempo<=0 || !std::isfinite(value.lastPpq)) return false;
    for(auto p:value.ppq) if(!std::isfinite(p)) return false;
    for(auto p:value.automationEndpoints) if(!std::isfinite(p) || p<0 || p>1) return false;
    for(const auto& frame:value.delayed) for(auto v:frame.volts) if(!std::isfinite(v)) return false;
    return true;
}
template<std::size_t N> bool textShape(const Text<N>& value) noexcept {
    return value.size<=N;
}
bool referenceShape(const MediaReference& value) noexcept {
    if(value.referencedBytes>2147483648ull || !textShape(value.location) || !textShape(value.rootHint) ||
       (value.storage!=Storage::Int32Pcm && value.storage!=Storage::Float32Pcm)) return false;
    switch(value.kind) {
        case ReferenceKind::None: return value.referencedBytes==0;
        case ReferenceKind::FactoryDemo:
            return findDemo(value.location.view()).has_value() && !value.rootHint.size &&
                !value.payloadOffset && !value.payloadBytes && value.referencedBytes;
        case ReferenceKind::ExternalFile:
        case ReferenceKind::ProjectRelative: return !value.location.view().empty();
        case ReferenceKind::PortablePayload:
            return !value.location.view().empty() && value.payloadBytes>0 &&
                value.payloadOffset<=std::numeric_limits<std::uint64_t>::max()-value.payloadBytes;
    }
    return false;
}
}
bool validSample(const SampleIdentity& s) noexcept {
    if(s.schema!=1 || s.rate==0 || s.rate>192000 || s.frames==0 ||
       (s.layout!=Layout::Mono && s.layout!=Layout::LeftRight)) return false;
    // Compare integer counts, without overflow or a rounded duration threshold.
    if(s.frames>std::uint64_t(s.rate)*300) return false;
    const auto channels=static_cast<std::uint64_t>(s.layout);
    return s.frames<=(512ull*1024*1024)/(channels*4);
}
bool validGeometry(const SampleIdentity& s, const Region& r, const SliceMap& slices) noexcept {
    if(!validSample(s) || r.start>=r.end || r.end>s.frames ||
       slices.requested<1 || slices.requested>64 ||
       slices.count!=std::min<std::uint64_t>(slices.requested,r.end-r.start)) return false;
    if(slices.boundaries[0]!=r.start || slices.boundaries[slices.count]!=r.end) return false;
    for(unsigned i=1;i<=slices.count;++i) if(slices.boundaries[i]<=slices.boundaries[i-1]) return false;
    return true;
}
bool validPatchValues(const PatchState& p) noexcept {
    if(p.schema!=1 || p.algorithm!=1 || p.factoryScales!=1 ||
       !plugin::validParameters(p.controls) || p.completedRevision>p.acceptedRevision || p.supersededRevision>p.acceptedRevision ||
       (p.pendingResetRevision && (p.pendingResetRevision<=p.completedRevision || p.pendingResetRevision>p.acceptedRevision || p.supersededRevision!=p.pendingResetRevision-1)) ||
       p.working.completedRevision>p.completedRevision || !archiveShape(p.working.engine) ||
       !control::BeatScheduler::valid(p.working.beat) || !control::BeatScheduler::validSeeds(p.working.initialBeat) ||
       !archiveShape(p.working.initialRestart) || !bridgeShape(p.working.bridge) ||
       !referenceShape(p.media) || !textShape(p.provenance.container) ||
       !textShape(p.provenance.codec) || !textShape(p.provenance.decoder) || !textShape(p.provenance.osBuild) || p.pendingIntentCount>32) return false;
    auto prior=std::max({p.completedRevision,p.supersededRevision,p.pendingResetRevision});
    for(unsigned i=0;i<p.pendingIntentCount;++i) {
        const auto& intent=p.pendingIntents[i];
        if(intent.revision<=prior || intent.revision>p.acceptedRevision || intent.kind>IntentKind::Cancelled ||
           !std::isfinite(intent.value) || ((intent.kind==IntentKind::Capture || intent.kind==IntentKind::Audition) && intent.folded) ||
           (!intent.folded && intent.kind!=IntentKind::Capture && intent.kind!=IntentKind::Audition && (!p.replay.revision || intent.revision<p.replay.revision)))return false;
        if(intent.kind==IntentKind::Parameter && !plugin::toNormalized(intent.parameter,intent.value))return false;
        if(intent.kind==IntentKind::Audition && (intent.value<0 || intent.value>63 || std::floor(intent.value)!=intent.value))return false;
        prior=intent.revision;
    }
    if(!p.hasSample) return p.media.kind==ReferenceKind::None && !p.captured.present &&
        p.sample.frames==0 && p.region.start==0 && p.region.end==0 && p.slices.count==0;
    if(p.media.kind==ReferenceKind::None || p.media.playable!=p.sample ||
       !validGeometry(p.sample,p.region,p.slices)) return false;
    const auto& c=p.captured;
    if(c.present && (c.sample!=p.sample || !validGeometry(c.sample,c.region,c.slices) ||
       !control::BeatScheduler::validSeeds(c.beatRestart) || !plugin::validParameters(c.controls) || !archiveShape(c.restart) ||
       c.factoryScales!=p.factoryScales || c.revision>p.acceptedRevision)) return false;
    if(p.replay.revision){
        const auto& r=p.replay;
        if(r.revision<=std::max(p.completedRevision,p.supersededRevision) || r.revision>p.acceptedRevision || r.sample!=p.sample ||
           !validGeometry(r.sample,r.region,r.slices) || !plugin::validParameters(r.controls) || !archiveShape(r.working.engine) ||
           !control::BeatScheduler::valid(r.working.beat) || !control::BeatScheduler::validSeeds(r.working.initialBeat) || !archiveShape(r.working.initialRestart) || !bridgeShape(r.working.bridge) || r.targetCount>r.targets.size())return false;
        bool found=false;unsigned targets=0;
        for(unsigned i=0;i<p.pendingIntentCount;++i){const auto& intent=p.pendingIntents[i];
            if(intent.revision==r.revision)found=intent.kind==IntentKind::Capture;
            if(intent.revision>r.revision && (intent.kind==IntentKind::NewPattern || intent.kind==IntentKind::Region || intent.kind==IntentKind::Slices || intent.kind==IntentKind::CaptureComplete)){
                if(targets>=r.targetCount || r.targets[targets].revision!=intent.revision)return false;
                const auto& t=r.targets[targets++];
                if(!validGeometry(r.sample,t.region,t.slices) || !plugin::validParameters(t.controls) || !t.latestSeed ||
                   (t.captured.present && (t.captured.sample!=r.sample || !validGeometry(r.sample,t.captured.region,t.captured.slices) ||
                    !control::BeatScheduler::validSeeds(t.captured.beatRestart) || !plugin::validParameters(t.captured.controls) || !archiveShape(t.captured.restart) || t.captured.revision>intent.revision)))return false;
            }
        }
        if(!found || targets!=r.targetCount)return false;
    }
    return true;
}
bool equalSlices(const SampleIdentity& s, const Region& r, std::uint32_t requested, SliceMap& destination) noexcept {
    if(!validSample(s) || r.start>=r.end || r.end>s.frames || requested<1 || requested>64) return false;
    SliceMap staged;
    staged.requested=requested;
    staged.count=static_cast<std::uint32_t>(std::min<std::uint64_t>(requested,r.end-r.start));
    staged.revision=destination.revision;
    // validSample limits extent to 57,600,000 frames; multiplication by <=64 is safe.
    for(unsigned i=0;i<=staged.count;++i) staged.boundaries[i]=r.start+i*(r.end-r.start)/staged.count;
    destination=staged;
    return true;
}
}
