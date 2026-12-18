// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Vst3Harness.h"
#include "TestHarness.h"
#include "RealtimeGuards.h"
#include "plugin/PluginIds.h"
#include "plugin/PluginSession.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <thread>
#include <unistd.h>
extern "C" Steinberg::IPluginFactory* PLUGIN_API GetPluginFactory();
namespace marbls::test {
inline Steinberg::FUID processorClass(){return {plugin::processorUid[0],plugin::processorUid[1],plugin::processorUid[2],plugin::processorUid[3]};}
inline std::shared_ptr<plugin::PluginSession> session(Steinberg::FUnknown& instance){
    plugin::IServiceProvider* provider=nullptr;REQUIRE(instance.queryInterface(plugin::IServiceProvider::iid,reinterpret_cast<void**>(&provider))==Steinberg::kResultOk);
    auto keep=Steinberg::owned(provider);auto result=keep->session();REQUIRE(result);return result;
}
struct OwnedWave {
    std::string path;
    explicit OwnedWave(std::int16_t left=8192,std::int16_t right=-4096,std::uint32_t frames=96000){
        char pattern[]="/tmp/marbls-plugin-wave-XXXXXX";auto fd=::mkstemp(pattern);REQUIRE(fd>=0);::close(fd);path=pattern;
        std::ofstream stream(path,std::ios::binary);const std::uint32_t bytes=frames*4;
        auto number=[&](std::uint32_t value,unsigned size){for(unsigned i=0;i<size;++i)stream.put(char(value>>(8*i)));};
        stream.write("RIFF",4);number(36+bytes,4);stream.write("WAVEfmt ",8);number(16,4);number(1,2);number(2,2);number(48000,4);number(192000,4);number(4,2);number(16,2);stream.write("data",4);number(bytes,4);
        for(unsigned i=0;i<frames;++i){number(static_cast<std::uint16_t>(left),2);number(static_cast<std::uint16_t>(right),2);}stream.close();REQUIRE(stream);
    }
    ~OwnedWave(){std::error_code ignored;std::filesystem::remove(path,ignored);}
};
inline sample::ImportTelemetry import(std::shared_ptr<plugin::PluginSession> service,std::string_view path){
    auto request=service->requestImport(path);REQUIRE(request);
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
    for(;;){auto status=service->importStatus();REQUIRE(status.request==request);
        if(status.stage==sample::ImportStage::Ready)return status;
        REQUIRE(status.stage!=sample::ImportStage::Failed && status.stage!=sample::ImportStage::TimedOut && status.stage!=sample::ImportStage::Cancelled);
        REQUIRE(std::chrono::steady_clock::now()<deadline);std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
inline Steinberg::Vst::ProcessContext context(std::uint64_t offset,double rate=48000,bool playing=true){
    Steinberg::Vst::ProcessContext value{};value.sampleRate=rate;value.tempo=120;value.projectTimeSamples=offset;value.projectTimeMusic=offset*2./rate;
    value.state=Steinberg::Vst::ProcessContext::kTempoValid|Steinberg::Vst::ProcessContext::kProjectTimeMusicValid;
    if(playing)value.state|=Steinberg::Vst::ProcessContext::kPlaying;return value;
}
inline double energy(Vst3Harness& host,int frames){
    double sum=0;for(int c=0;c<2;++c)for(int i=0;i<frames;++i){auto v=host.data().symbolicSampleSize==Steinberg::Vst::kSample32?host.sample32(c,i):host.sample64(c,i);REQUIRE(std::isfinite(v));sum+=v*v;}return sum;
}
inline void poison(Vst3Harness& host,int frames){for(int c=0;c<2;++c){if(host.data().symbolicSampleSize==Steinberg::Vst::kSample32)std::fill_n(host.data().outputs[0].channelBuffers32[c],frames,1.f);else std::fill_n(host.data().outputs[0].channelBuffers64[c],frames,1.);}}
inline state::PatchState saved(Vst3Harness& host){
    Steinberg::MemoryStream stream;REQUIRE(host.component().getState(&stream)==Steinberg::kResultOk);
    REQUIRE(stream.getSize()>0 && stream.getSize()<=state::maxPayloadBytes+state::stateHeaderBytes);state::PatchState patch;
    REQUIRE(state::decodeState({reinterpret_cast<const std::uint8_t*>(stream.getData()),static_cast<std::size_t>(stream.getSize())},patch)==state::StateError::None);return patch;
}
}
