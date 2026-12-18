// SPDX-License-Identifier: AGPL-3.0-only
#include "plugin/PluginSession.h"
#include <atomic>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <thread>
using namespace marbls;
namespace {
std::uint64_t now(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
struct Stages {
    std::array<std::atomic<std::uint64_t>,15> first{};
    static void checkpoint(void* context,sample::ImportStage stage,std::uint64_t,std::uint64_t) noexcept {
        auto& first=static_cast<Stages*>(context)->first[unsigned(stage)];std::uint64_t empty=0;
        if(first.load(std::memory_order_relaxed)==0)first.compare_exchange_strong(empty,now(),std::memory_order_relaxed);
    }
};
}
int main(int argc,char** argv){
    if(argc!=4){std::cerr<<"usage: import_qualification SOURCE EXPECTED DEADLINE_SECONDS\n";return 2;}
    const std::string expected=argv[2];const double deadline=std::stod(argv[3]);Stages stages;sample::ImportOptions options;
    options.hooks.context=&stages;options.hooks.checkpoint=Stages::checkpoint;
    auto service=std::make_shared<plugin::PluginSession>(options);
    auto accepted=now();auto request=service->requestImport(argv[1]);auto acknowledged=now();
    sample::ImportTelemetry status;
    do {
        status=service->importStatus();
        if(status.stage>=sample::ImportStage::Ready || !request)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }while(now()-accepted<35000000000ull);
    auto completed=now();const auto ready=status.stage==sample::ImportStage::Ready;
    auto preview=service->preview();
    const bool correct=expected=="accept"?ready:status.stage==sample::ImportStage::Failed &&
        status.status.error==(expected=="reject_source_size"?sample::ImportError::SourceLimit:sample::ImportError::DurationLimit);
    bool pass=request && correct && acknowledged-accepted<=100000000 && completed-accepted<=std::uint64_t(deadline*1e9);
    if(ready)pass&=preview.request==request && preview.identity.frames>0 && preview.pointCount>0 && preview.pointCount<=2048;
    std::cout<<"{\"source\":"<<std::quoted(argv[1])<<",\"expected\":"<<std::quoted(expected)<<",\"source_bytes\":"<<std::filesystem::file_size(argv[1])
        <<",\"ack_ns\":"<<acknowledged-accepted<<",\"request_to_observed_ready_or_rejection_ns\":"<<completed-accepted
        <<",\"service_elapsed_ns\":"<<status.elapsedNanoseconds<<",\"stage\":"<<unsigned(status.stage)<<",\"error\":"<<unsigned(status.status.error)
        <<",\"message\":"<<std::quoted(status.status.message)<<",\"hashed_bytes\":"<<status.hashedBytes<<",\"decoded_frames\":"<<status.decodedFrames
        <<",\"maximum_read_bytes\":"<<status.maximumReadBytes<<",\"waveform_bytes\":"<<status.waveformBytes
        <<",\"codec_scratch_bytes\":"<<status.codecScratchBytes<<",\"peak_reserved_bytes\":"<<status.peakAccountedBytes
        <<",\"preview_points\":"<<preview.pointCount<<",\"deadline_seconds\":"<<deadline<<",\"pass\":"<<(pass?"true":"false")<<",\"stage_first_ns_from_request\":[";
    for(unsigned i=0;i<15;++i){if(i)std::cout<<',';auto time=stages.first[i].load();if(time)std::cout<<time-accepted;else std::cout<<"null";}
    std::cout<<"]}\n";return pass?0:1;
}
