// SPDX-License-Identifier: AGPL-3.0-only
// External SDK host: loads the requested bundle, never links the product runtime.
#import <Foundation/Foundation.h>
#include "Vst3Harness.h"
#include "TestHarness.h"
#include "SdkStress.h"
#include "plugin/PluginIds.h"
#include "state/StateCodec.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/common/memorystream.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <memory>
#include <string_view>
#include <vector>

using namespace Steinberg;
using namespace Steinberg::Vst;
namespace {
constexpr unsigned defaultRate=48000;
unsigned number(const char* argument) {
    std::string_view text(argument); unsigned value{};
    const auto parsed=std::from_chars(text.data(),text.data()+text.size(),value);
    REQUIRE(parsed.ec==std::errc{} && parsed.ptr==text.data()+text.size());
    return value;
}
struct Output {
    std::unique_ptr<FILE,decltype(&std::fclose)> file;
    explicit Output(const char* path):file(std::fopen(path,"wbx"),&std::fclose){REQUIRE(file);}
    void bytes(const void* data,std::size_t size){REQUIRE(std::fwrite(data,1,size,file.get())==size);}
    void u32(std::uint32_t value){bytes(&value,sizeof(value));}
    void u16(std::uint16_t value){bytes(&value,sizeof(value));}
    void finish(){REQUIRE(std::fflush(file.get())==0);REQUIRE(std::fclose(file.release())==0);}
};
std::vector<std::uint8_t> stateBytes(const char* path) {
    std::ifstream input(path,std::ios::binary|std::ios::ate);const auto size=input.tellg();
    REQUIRE(size>0 && size<=std::streamoff(marbls::state::maxPayloadBytes+marbls::state::stateHeaderBytes));
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));input.seekg(0);
    input.read(reinterpret_cast<char*>(bytes.data()),size);REQUIRE(input.good());return bytes;
}
void waveHeader(Output& output, unsigned total, unsigned rate) {
    output.bytes("RIFF",4);output.u32(36+total*8);output.bytes("WAVEfmt ",8);
    output.u32(16);output.u16(3);output.u16(2);output.u32(rate);output.u32(rate*8);output.u16(8);output.u16(32);
    output.bytes("data",4);output.u32(total*8);
}

int stress(int argc, char** argv) {
    using marbls::test::SdkStress;
    const bool history = argc == 8 && std::string_view(argv[7]) == "--history";
    REQUIRE(argc == 7 || history);
    const std::string_view mode(argv[2]);
    REQUIRE(mode == "realtime" || mode == "default" || mode == "burst");
    std::string error;
    auto module = VST3::Hosting::Module::create(argv[3], error);
    if (!module) throw std::runtime_error(error);
    auto words = marbls::plugin::processorUid;
    if (history) words[3] += 43; // Existing external T100 HistoryProbe class.
    FUID uid(words[0], words[1], words[2], words[3]);
    marbls::test::Vst3Harness host(*module->getFactory().get(), uid);
    auto bytes = stateBytes(argv[4]);
    MemoryStream state(bytes.data(), bytes.size());
    REQUIRE(host.component().setState(&state) == kResultOk);
    SdkStress trial;
    Output trace(argv[6]), output(argv[5]);
    host.prepare(trial.rate, trial.block, kSample32, kRealtime);
    trial.play(host, mode);
    host.stop();
    for (float sample : trial.audio) REQUIRE(std::isfinite(sample));
    waveHeader(output, trial.calls * trial.block, trial.rate);
    output.bytes(trial.audio.data(), trial.audio.size() * sizeof(float));
    output.finish();
    trace.bytes(trial.stamps.data(), trial.stamps.size() * sizeof(SdkStress::Stamp));
    trace.finish();
    std::cout << R"({"scope":"sdk-stress","mode":")" << mode
              << R"(","history":)" << (history ? "true" : "false")
              << R"(,"rate":)" << trial.rate << R"(,"block_frames":)" << trial.block
              << R"(,"callbacks":)" << trial.calls << R"(,"playing":)" << trial.playing
              << R"(,"numer":)" << trial.timebase.numer << R"(,"denom":)" << trial.timebase.denom
              << R"(,"period":)" << trial.period
              << R"(,"requested":)" << (mode == "realtime" ? trial.period / 4 : 0)
              << R"(,"policy_before":)" << trial.policyBefore
              << R"(,"policy_after":)" << trial.policyAfter << "}\n";
    return 0;
}
}
int main(int argc,char** argv){@autoreleasepool {try {
    static_assert(std::endian::native==std::endian::little);
    if (argc > 1 && std::string_view(argv[1]) == "--stress") return stress(argc, argv);
    const bool empty=argc==4 && std::string_view(argv[1])=="--empty-state";
    if(!empty && argc!=7 && argc!=8 && argc!=9){std::cerr<<"Usage: bundle_transport_probe BUNDLE STATE TOTAL_FRAMES STOP_FRAME BLOCK_FRAMES OUTPUT.wav [RATE_HZ [FINAL_STATE.bin]]\n"
        <<"       bundle_transport_probe --stress realtime|default|burst BUNDLE STATE OUTPUT.wav TRACE.bin [--history]\n"
        <<"       bundle_transport_probe --empty-state BUNDLE OUTPUT.bin\n";return 2;}
    const unsigned rate=argc>=8?number(argv[7]):defaultRate;
    REQUIRE(rate==44100 || rate==48000 || rate==88200 || rate==96000 || rate==176400 || rate==192000);
    const unsigned total=empty?0:number(argv[3]),stop=empty?0:number(argv[4]),block=empty?0:number(argv[5]);
    if(!empty)REQUIRE(total>0 && total<=1200u*rate && stop<=total && block>0 && block<=65536);
    std::string error;auto module=VST3::Hosting::Module::create(argv[empty?2:1],error);
    if(!module)throw std::runtime_error(error);
    const auto words=marbls::plugin::processorUid;FUID uid(words[0],words[1],words[2],words[3]);
    marbls::test::Vst3Harness host(*module->getFactory().get(),uid);
    if(empty){MemoryStream state;REQUIRE(host.component().getState(&state)==kResultOk);
        REQUIRE(state.getSize()>0);Output output(argv[3]);output.bytes(state.getData(),state.getSize());output.finish();
        std::cout<<"{\"empty_state_bytes\":"<<state.getSize()<<"}\n";return 0;}
    auto bytes=stateBytes(argv[2]);MemoryStream state(bytes.data(),bytes.size());
    REQUIRE(host.component().setState(&state)==kResultOk);
    host.prepare(rate,block,kSample32,kOffline);
    const auto latency=host.processor().getLatencySamples(),tail=host.processor().getTailSamples();
    std::unique_ptr<Output> snapshot;
    if(argc==9){
        REQUIRE(std::string_view(argv[6])!=argv[8]);
        snapshot=std::make_unique<Output>(argv[8]);
    }
    Output output(argv[6]);waveHeader(output, total, rate);
    std::vector<float> interleaved(block*2);
    std::uint64_t playingFrames=0,stoppedFrames=0,callbacks=0;
    double peak=0,postReleasePeak=0;std::int64_t first=-1,last=-1;
    for(unsigned at=0;at<total;){
        unsigned count=std::min(block,total-at);if(at<stop)count=std::min(count,stop-at);
        ProcessContext context{};context.sampleRate=rate;context.tempo=120;
        context.projectTimeSamples=std::min(at,stop);context.projectTimeMusic=context.projectTimeSamples*2./rate;
        context.state=ProcessContext::kTempoValid|ProcessContext::kProjectTimeMusicValid;
        if(at<stop){context.state|=ProcessContext::kPlaying;playingFrames+=count;}else stoppedFrames+=count;
        host.data().processContext=&context;REQUIRE(host.process(count)==kResultOk);++callbacks;
        for(unsigned i=0;i<count;++i)for(unsigned c=0;c<2;++c){
            const float value=host.sample32(c,i);REQUIRE(std::isfinite(value));interleaved[i*2+c]=value;
            peak=std::max(peak,double(std::abs(value)));
            if(value!=0){if(first<0)first=at+i;last=at+i;}
            if(at+i>=std::uint64_t(stop)+rate/20+latency)postReleasePeak=std::max(postReleasePeak,double(std::abs(value)));
        }
        output.bytes(interleaved.data(),count*8);at+=count;
    }
    host.data().processContext=nullptr;
    if(snapshot){
        MemoryStream finalState;
        REQUIRE(host.component().getState(&finalState)==kResultOk && finalState.getSize()>0);
        snapshot->bytes(finalState.getData(),finalState.getSize());
        snapshot->finish();
    }
    host.stop();output.finish();
    std::cout<<std::setprecision(17)<<"{\"rate\":"<<rate<<",\"frames\":"<<total<<",\"stop_frame\":"<<stop
        <<",\"block_frames\":"<<block<<",\"playing_frames\":"<<playingFrames<<",\"stopped_frames\":"<<stoppedFrames
        <<",\"callbacks\":"<<callbacks<<",\"latency_samples\":"<<latency<<",\"initial_reported_tail_samples\":"<<tail<<",\"reported_tail_samples\":"<<host.processor().getTailSamples()
        <<",\"peak\":"<<peak<<",\"first_nonzero_frame\":"<<first<<",\"last_nonzero_frame\":"<<last
        <<",\"post_release_peak\":"<<postReleasePeak<<"}\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}}
