// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "SincReader.h"
#include "Envelope.h"
#include "Playhead.h"
#include "LinearRamp.h"
#include <span>
#include "control/LaneMapping.h"
namespace marbls::dsp {
enum class VoiceAdmission { Started, Full, Invalid };
class VoicePool {
public:
    VoiceAdmission start(const sample::SampleAsset&,const control::MappedEvent&,unsigned hostRate) noexcept;
    std::array<double,2> render() noexcept;
    void releaseAll(double fadeMs=5) noexcept;
    void releaseGeneration(sample::Generation,double fadeMs=5) noexcept;
    bool relinkGeneration(sample::Generation from,sample::Generation to,const sample::SampleAsset&) noexcept;
    void releaseLane(unsigned,double fadeMs=5) noexcept;
    bool setLaneGainPan(unsigned,double db,double pan) noexcept;
    unsigned midiCount() const noexcept;
    void clear() noexcept;
    unsigned activeCount() const noexcept;
    unsigned laneCount(unsigned lane) const noexcept;
    bool references(sample::Generation) const noexcept;
    std::uint64_t overloads() const noexcept {return dropped;}
    unsigned playheads(std::span<Playhead>) const noexcept;
private:
    struct Voice {
        SincReader reader;Envelope envelope;control::MappedEvent event;
        SincReader::Frames dry{};
        LinearRamp gain,pan;
        double releaseOrigin=1;
        std::uint64_t frame{};unsigned rate{},channels{},releaseFrame{},releaseFrames{};
        bool active{},releasing{};
    };
    static double releaseGain(const Voice&) noexcept;
    static void beginRelease(Voice&,double) noexcept;
    std::array<Voice,24> voices{};
    std::uint64_t dropped{};
};
}
