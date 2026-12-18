// SPDX-License-Identifier: AGPL-3.0-only
#include "ImportFixture.h"
#include "sample/CodecMemory.h"
#include <barrier>
#include <thread>
using namespace marbls;
const char* file(std::string_view id){for(auto& f:test::importFixtures)if(f.id==id)return f.file;throw std::runtime_error("fixture missing");}
int main(){int failures=0;
    for(auto id:{"OGG-libvorbis-48000-2ch-32bit","FLAC-flac-48000-2ch-24bit"}){
        failures+=test::run(std::string(id)+" actual codec scratch ceiling",[&]{
            test::FixtureSource source(file(id));sample::CodecMemoryScope scope(1);
            auto decoded=sample::decodeAudio(source.source());
            REQUIRE(!decoded.status && !decoded.audio && scope.failed());
            REQUIRE(decoded.status.error==sample::ImportError::MemoryLimit || decoded.status.error==sample::ImportError::Allocation);
            REQUIRE(scope.peakBytes()<=1 && scope.liveBytes()==0);
        });
        failures+=test::run(std::string(id)+" every codec allocation failure unwinds safely",[&]{
            test::FixtureSource source(file(id));std::uint64_t count=0;
            {sample::CodecMemoryScope scope;auto decoded=sample::decodeAudio(source.source());REQUIRE(decoded.status && decoded.audio);
             count=scope.allocationCount();REQUIRE(count>0 && scope.peakBytes()>0 && scope.peakBytes()<=128ull*1024*1024 && scope.liveBytes()==0);}
            for(std::uint64_t allocation=1;allocation<=count;++allocation){
                sample::CodecMemoryScope scope(128ull*1024*1024,allocation);auto decoded=sample::decodeAudio(source.source());
                REQUIRE(!decoded.status && !decoded.audio && scope.failed());REQUIRE(scope.liveBytes()==0);
            }
            {sample::CodecMemoryScope recovered;auto decoded=sample::decodeAudio(source.source());REQUIRE(decoded.status && decoded.audio && recovered.liveBytes()==0);}
            std::cout << "INJECTED " << id << " allocations=" << count << '\n';
        });
    }
    failures+=test::run("codec ceilings and failed allocation cleanup are worker-local",[]{
        std::barrier rendezvous(2);std::array<bool,2> results{};
        auto worker=[&](unsigned index){
            test::FixtureSource source(file("OGG-libvorbis-48000-2ch-32bit"));
            sample::CodecMemoryScope scope(128ull*1024*1024,index?0:3);
            rendezvous.arrive_and_wait();auto decoded=sample::decodeAudio(source.source());
            results[index]=index?bool(decoded.status && decoded.audio && !scope.failed()):
                bool(!decoded.status && !decoded.audio && scope.failed());
            results[index]=results[index] && scope.liveBytes()==0;
        };
        std::thread first(worker,0),second(worker,1);first.join();second.join();
        REQUIRE(results[0] && results[1]);
    });
    return failures?1:0;
}
