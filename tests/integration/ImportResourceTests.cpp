// SPDX-License-Identifier: AGPL-3.0-only
#include "ImportServiceFixture.h"
#include "ProcessMemory.h"
using namespace marbls;
int main(){int failures=0;
    failures+=test::run("logical source, duration and independent typed-storage ceilings",[]{
        constexpr auto GiB=1024ull*1024*1024,MiB=1024ull*1024;
        REQUIRE(sample::validateImportSize(2*GiB,1,48000,2));
        REQUIRE(sample::validateImportSize(2*GiB+1,1,48000,2).error==sample::ImportError::SourceLimit);
        REQUIRE(sample::validateImportSize(44,192000ull*300,192000,2));
        REQUIRE(sample::validateImportSize(44,192000ull*300+1,192000,2).error==sample::ImportError::DurationLimit);
        REQUIRE(sample::playableBytes(512*MiB/8,2)==512*MiB);
        REQUIRE(!sample::playableBytes(512*MiB/8+1,2));
        REQUIRE(!sample::playableBytes(UINT64_MAX,2));REQUIRE(!sample::playableBytes(1,0));
        REQUIRE(!sample::validateImportSize(44,0,48000,2));REQUIRE(!sample::validateImportSize(44,1,192001,2));
    });
    unsigned resources=0;
    for(auto& f:test::importFixtures)if(f.resource){++resources;failures+=test::run(f.id,[&]{
        test::ImportRig r;test::MemoryObservation memory;std::uint64_t checkpoints=0;
        r.action=[&](auto,auto,auto){if(++checkpoints%16==0)memory.sample();};
        auto path=test::fixturePath(f.id);auto id=r.importer->request(path);REQUIRE(id);r.importer->work();memory.sample();auto t=r.importer->telemetry();
        if(std::string_view(f.expected)=="accept"){
            REQUIRE(t.stage==sample::ImportStage::Ready);auto next=r.apply();auto* asset=r.assets.borrow(next);REQUIRE(asset && asset->identity.frames==f.frames);
            REQUIRE(t.hashedBytes>=std::filesystem::file_size(path));REQUIRE(t.decodedFrames==f.frames);
            REQUIRE(t.maximumReadBytes>0 && t.maximumReadBytes<=65536);
            REQUIRE(t.waveformBytes>0 && t.waveformBytes<=16*test::ImportRig::MiB);
            REQUIRE(t.codecScratchBytes>0 && t.codecScratchBytes<=128*test::ImportRig::MiB);
            REQUIRE(t.peakAccountedBytes<=plugin::InstanceServices::replacementLimit);
            REQUIRE(r.assets.acknowledgeRetired(r.active));r.assets.reclaim();r.active=next;
        }else{
            REQUIRE(t.stage==sample::ImportStage::Failed);r.unchanged();
            if(std::string_view(f.expected)=="reject_source_size"){
                REQUIRE(t.status.error==sample::ImportError::SourceLimit && t.hashedBytes==0 && t.decodedFrames==0);
                REQUIRE(r.visits[unsigned(sample::ImportStage::Hash)]==0 && r.visits[unsigned(sample::ImportStage::Decode)]==0);
            }else REQUIRE(t.status.error==sample::ImportError::DurationLimit && t.decodedFrames==0);
        }
        REQUIRE(r.assets.accountedBytes()<=plugin::InstanceServices::steadyLimit);memory.report(f.id,t.peakAccountedBytes,r.assets.accountedBytes());
    });}
    failures+=test::run("all eight actual resource fixtures are exercised",[&]{REQUIRE(resources==8);});
    for(auto stage:{sample::ImportStage::Queued,sample::ImportStage::Open,sample::ImportStage::Probe,sample::ImportStage::Hash,sample::ImportStage::Decode,sample::ImportStage::Identity,sample::ImportStage::Waveform,sample::ImportStage::Verify,sample::ImportStage::Publish}){
        failures+=test::run("request deadline includes stage "+std::to_string(unsigned(stage)),[&]{
            test::ImportRig r;bool injected=false;r.action=[&](auto current,auto,auto){if(current==stage && !injected){r.now+=31000000000ull;injected=true;}};
            r.importer->request(r.copy("WAV-pcm-48000-2ch-16bit"));
            if(stage==sample::ImportStage::Queued){r.now+=31000000000ull;injected=true;}
            r.importer->work();auto t=r.importer->telemetry();REQUIRE(injected);
            REQUIRE(t.stage==sample::ImportStage::TimedOut && t.elapsedNanoseconds>=31000000000ull && !t.performancePassed);r.unchanged();
        });
    }
    failures+=test::run("retirement waiting counts against original request deadline",[]{
        test::ImportRig r;auto path=r.copy("WAV-pcm-48000-2ch-16bit");REQUIRE(r.assets.acquireLease(r.active));
        r.importer->request(path);r.importer->work();auto next=r.apply();state::PatchState baseline;REQUIRE(r.coordinator.saveValues(baseline));
        r.importer->request(path);r.importer->work();REQUIRE(r.importer->telemetry().stage==sample::ImportStage::Retirement);
        r.now+=31000000000ull;r.importer->work();auto t=r.importer->telemetry();REQUIRE(t.stage==sample::ImportStage::TimedOut && !t.performancePassed);
        state::PatchState current;REQUIRE(r.coordinator.saveValues(current) && current==baseline);REQUIRE(r.assets.borrow(next));
        REQUIRE(r.assets.acknowledgeRetired(r.active));REQUIRE(r.assets.releaseLease(r.active));r.assets.reclaim();r.active=next;
    });
    failures+=test::run("waveform preserves extrema within its accounted ceiling",[]{
        test::ImportRig r;r.importer->request(r.copy("WAV-pcm-48000-2ch-16bit"));r.importer->work();auto next=r.apply();auto* asset=r.assets.borrow(next);REQUIRE(asset);
        float low=0,high=0;for(auto p:asset->waveform){low=std::min(low,p.minimum);high=std::max(high,p.maximum);}
        std::visit([&](auto& planes){for(auto& plane:planes)for(auto v:plane){double value;if constexpr(std::is_integral_v<decltype(v)>)value=v/2147483648.;else value=v;REQUIRE(value>=low-1e-6 && value<=high+1e-6);}},asset->pcm);
        REQUIRE(asset->waveform.capacity()*sizeof(sample::WavePoint)<=16*test::ImportRig::MiB);
        REQUIRE(r.importer->telemetry().waveformBytes>=asset->waveform.capacity()*sizeof(sample::WavePoint));
    });
    failures+=test::run("portable save lease and concurrent replacement admission never create a third decoded generation",[]{
        test::ImportRig r;test::MemoryObservation memory;auto path=r.copy("WAV-pcm-48000-2ch-16bit");
        r.importer->request(path);r.importer->work();auto first=r.apply();REQUIRE(r.assets.acknowledgeRetired(r.active));r.assets.reclaim();r.active=first;
        REQUIRE(r.assets.acquireLease(first));r.importer->request(path);r.importer->work();auto second=r.apply();REQUIRE(r.assets.acknowledgeRetired(first));
        REQUIRE(r.assets.reclaim()==0 && r.assets.assetCount()==2);r.active=second;
        auto before=std::make_unique<state::PatchState>();REQUIRE(r.coordinator.saveValues(*before));std::uint64_t replacement=0;bool coherent=false;
        r.action=[&](auto stage,auto,auto){memory.sample();if(stage!=sample::ImportStage::Hash || replacement)return;
            std::jthread requester([&]{auto saved=std::make_unique<state::PatchState>();coherent=r.coordinator.saveValues(*saved) && *saved==*before;
                replacement=r.importer->request(path);});requester.join();};
        const auto preset=(r.owned/"pressure.marbls").string();REQUIRE(r.importer->requestMedia(sample::MediaOperation::SavePortable,preset));r.importer->work();
        REQUIRE(replacement && coherent && r.assets.assetCount()==2 && !std::filesystem::exists(preset));r.action={};r.importer->work();
        REQUIRE(r.importer->telemetry().stage==sample::ImportStage::Retirement && r.assets.assetCount()==2 && r.coordinator.pendingCount()<=32);
        auto retained=std::make_unique<state::PatchState>();REQUIRE(r.coordinator.saveValues(*retained) && *retained==*before);
        REQUIRE(r.assets.releaseLease(first));REQUIRE(r.assets.reclaim()==1);r.importer->work();auto status=r.importer->telemetry();
        REQUIRE(status.stage==sample::ImportStage::Ready && status.request==replacement && r.assets.assetCount()==2);
        REQUIRE(status.peakAccountedBytes<=plugin::InstanceServices::replacementLimit && r.assets.accountedBytes()<=plugin::InstanceServices::replacementLimit);
        // Ready plus the previous active sample is the replacement phase. The
        // steady ceiling applies after audio hands off and retirement completes.
        auto third=r.apply();REQUIRE(r.assets.acknowledgeRetired(second));REQUIRE(r.assets.reclaim()==1);r.active=third;
        REQUIRE(r.assets.assetCount()==1 && r.assets.accountedBytes()<=plugin::InstanceServices::steadyLimit);
        memory.report("portable-save-replacement-lease",status.peakAccountedBytes,r.assets.accountedBytes());
    });
    return failures?1:0;
}
