// SPDX-License-Identifier: AGPL-3.0-only
#include "ImportServiceFixture.h"
#include <condition_variable>
using namespace marbls;
int main(){int failures=0;
    failures+=test::run("request acknowledgement, complete immutable publication and editor closure",[]{
        test::ImportRig r;auto path=r.copy("WAV-pcm-48000-2ch-16bit");
        struct View {sample::ImportService& service;std::uint64_t choose(std::string_view p){return service.request(p);}};
        std::uint64_t id;{View view{*r.importer};id=view.choose(path);}
        REQUIRE(id && r.importer->telemetry().stage==sample::ImportStage::Queued);
        REQUIRE(r.assets.assetCount()==1 && r.visits[unsigned(sample::ImportStage::Decode)]==0);
        REQUIRE(r.importer->work());auto next=r.apply();auto* asset=r.assets.borrow(next);REQUIRE(asset && asset->valid());
        REQUIRE(asset->identity.frames==3000 && asset->provenance.originalBytes>0 && !asset->waveform.empty());
        REQUIRE(r.assets.borrow(r.active)); // Previous generation survives until audio acknowledgement.
    });
    failures+=test::run("decode failure retains complete prior patch and capture",[]{
        test::ImportRig r;auto id=r.importer->request(r.copy("wav-truncated-data"));REQUIRE(id);r.importer->work();
        REQUIRE(r.importer->telemetry().stage==sample::ImportStage::Failed);r.unchanged();
    });
    for(auto stage:{sample::ImportStage::Hash,sample::ImportStage::Decode,sample::ImportStage::Identity,sample::ImportStage::Waveform,sample::ImportStage::Verify,sample::ImportStage::Publish}){
        failures+=test::run("cancellation in preparation stage "+std::to_string(unsigned(stage)),[&]{
            test::ImportRig r;bool cancelled=false;r.action=[&](auto current,auto id,auto progress){
                if(current==stage && !cancelled && (progress || stage==sample::ImportStage::Publish)){cancelled=r.importer->cancel(id);}
            };
            auto id=r.importer->request(r.copy("WAV-pcm-48000-2ch-16bit"));r.importer->work();
            REQUIRE(cancelled && r.importer->telemetry().request==id);
            REQUIRE(r.importer->telemetry().stage==sample::ImportStage::Cancelled);r.unchanged();
        });
    }
    for(bool growth:{false,true})failures+=test::run(growth?"source growth after preflight":"same-size source mutation after hashing",[&]{
        test::ImportRig r;auto path=r.copy("WAV-pcm-48000-2ch-16bit");bool changed=false;
        r.action=[&](auto stage,auto,auto){if(stage!=sample::ImportStage::Decode || changed)return;
            std::fstream file(path,std::ios::in|std::ios::out|std::ios::binary);
            file.seekp(growth?0:48,growth?std::ios::end:std::ios::beg);file.put('z');file.flush();changed=bool(file);
        };
        r.importer->request(path);r.importer->work();REQUIRE(changed);
        auto t=r.importer->telemetry();REQUIRE(t.stage==sample::ImportStage::Failed && t.status.error==sample::ImportError::ChangedSource);r.unchanged();
    });
    failures+=test::run("pathname replacement cannot combine descriptor and metadata from different sources",[]{
        test::ImportRig r;auto path=r.copy("WAV-pcm-48000-2ch-16bit");auto other=r.copy("WAV-pcm-44100-1ch-24bit","other.wav");bool changed=false;
        r.action=[&](auto stage,auto,auto){if(stage==sample::ImportStage::Hash && !changed){changed=::rename(other.c_str(),path.c_str())==0;}};
        r.importer->request(path);r.importer->work();REQUIRE(changed && r.importer->telemetry().status.error==sample::ImportError::ChangedSource);r.unchanged();
    });
    failures+=test::run("new request at final publication barrier supersedes the old decode",[]{
        test::ImportRig r;auto a=r.copy("WAV-pcm-48000-2ch-16bit");auto b=r.copy("WAV-pcm-44100-1ch-24bit","next.wav");
        std::uint64_t newer=0;r.action=[&](auto stage,auto,auto){if(stage==sample::ImportStage::Publish && !newer){
            std::thread control([&]{newer=r.importer->request(b);});control.join();
        }};
        auto first=r.importer->request(a);r.importer->work();REQUIRE(newer>first);r.unchanged();
        r.action={};REQUIRE(r.importer->work());auto next=r.apply();REQUIRE(r.assets.borrow(next)->identity.rate==44100);
    });
    failures+=test::run("foreign thread cannot execute the bound worker's import job",[]{
        test::ImportRig r;r.importer->request(r.copy("WAV-pcm-48000-2ch-16bit"));bool progressed=true;
        std::thread foreign([&]{progressed=r.importer->work();});foreign.join();
        REQUIRE(!progressed && r.importer->telemetry().stage==sample::ImportStage::Queued);r.unchanged();
        REQUIRE(r.importer->work());r.apply();
    });
    failures+=test::run("oversized source rejects before retirement with an unconsumed replacement",[]{
        test::ImportRig r;auto path=r.copy("WAV-pcm-48000-2ch-16bit");
        r.importer->request(path);r.importer->work();
        // Deliberately do not consume the audio command: active + Ready fills
        // both slots, as a host with no callbacks can leave them.
        const auto pending=r.importer->telemetry().generation;
        REQUIRE(pending && r.assets.assetCount()==2);
        state::PatchState baseline;REQUIRE(r.coordinator.saveValues(baseline));
        auto oversized=r.owned/"oversized.mp4";
        {std::ofstream file(oversized);REQUIRE(file.good());}
        std::filesystem::resize_file(oversized,2ull*1024*1024*1024+1);
        const auto decodeVisits=r.visits[unsigned(sample::ImportStage::Decode)];
        r.importer->request(oversized.string());r.importer->work();
        const auto status=r.importer->telemetry();
        REQUIRE(status.stage==sample::ImportStage::Failed);
        REQUIRE(status.status.error==sample::ImportError::SourceLimit);
        REQUIRE(status.hashedBytes==0 && status.decodedFrames==0);
        REQUIRE(r.visits[unsigned(sample::ImportStage::Retirement)]==0);
        REQUIRE(r.visits[unsigned(sample::ImportStage::Decode)]==decodeVisits);
        state::PatchState current;REQUIRE(r.coordinator.saveValues(current) && current==baseline);
        REQUIRE(r.assets.assetCount()==2 && r.assets.borrow(r.active));
        REQUIRE(r.assets.cancelReady(pending));r.assets.reclaim();
    });
    failures+=test::run("retirement and portable leases prevent allocating a third generation",[]{
        test::ImportRig r;REQUIRE(r.assets.acquireLease(r.active));auto path=r.copy("WAV-pcm-48000-2ch-16bit");
        r.importer->request(path);r.importer->work();auto next=r.apply();
        auto decodeVisits=r.visits[unsigned(sample::ImportStage::Decode)];auto id=r.importer->request(path);r.importer->work();
        REQUIRE(r.importer->telemetry().stage==sample::ImportStage::Retirement && r.assets.assetCount()==2);
        REQUIRE(r.visits[unsigned(sample::ImportStage::Decode)]==decodeVisits);
        REQUIRE(r.assets.acknowledgeRetired(r.active));r.importer->work();REQUIRE(r.assets.assetCount()==2);
        REQUIRE(r.importer->cancel(id));r.importer->work();REQUIRE(r.importer->telemetry().stage==sample::ImportStage::Cancelled);
        REQUIRE(r.assets.releaseLease(r.active));r.assets.reclaim();r.active=next;
    });
    for(auto kind:{sample::ImportAllocation::CodecScratch,sample::ImportAllocation::Pcm,sample::ImportAllocation::Waveform,sample::ImportAllocation::Publication}){
        failures+=test::run("allocation failure rolls back stage "+std::to_string(unsigned(kind)),[&]{
            test::ImportRig r;r.failAllocation=kind;r.importer->request(r.copy("WAV-pcm-48000-2ch-16bit"));r.importer->work();
            REQUIRE(r.importer->telemetry().stage==sample::ImportStage::Failed);r.unchanged();
            REQUIRE(r.assets.accountedBytes()==97*test::ImportRig::MiB);
        });
    }
    failures+=test::run("scratch reservation includes fixed buffers before any codec work",[]{
        sample::ImportOptions options;options.scratchLimit=1;test::ImportRig r(options);
        r.importer->request(r.copy("WAV-pcm-48000-2ch-16bit"));r.importer->work();
        REQUIRE(r.importer->telemetry().stage==sample::ImportStage::Failed);
        REQUIRE(r.importer->telemetry().status.error==sample::ImportError::MemoryLimit);r.unchanged();
    });
    return failures?1:0;
}
