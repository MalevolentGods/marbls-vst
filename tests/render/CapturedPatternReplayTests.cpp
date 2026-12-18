// SPDX-License-Identifier: AGPL-3.0-only
#include "PatternFixture.h"
#include "EditedRenderQualification.h"
#include "state/MediaIdentity.h"
#include <CommonCrypto/CommonDigest.h>
using namespace marbls;
namespace {
sample::DecodedAudio sourceAudio(){
    sample::FloatPlanes pcm;pcm[0].resize(48000);pcm[1].resize(48000);
    for(unsigned i=0;i<48000;++i){pcm[0][i]=float(.35*std::sin(2*std::numbers::pi*220*i/48000));pcm[1][i]=float(.3*std::sin(2*std::numbers::pi*331*i/48000));}
    sample::DecodedAudio result;result.rate=48000;result.channels=result.sourceChannels=2;result.depth=32;
    result.frames=result.rawFrames=result.validEnd=48000;result.decoder="source-generated-cpp-sin/1";result.pcm=std::move(pcm);return result;
}
control::RuntimeEngineState restartState(unsigned seed,bool captured){
    control::MarblesEngine engine;engine.init(seed);
    if(captured){control::EngineParameters parameters;parameters.clock=1;parameters.rate=36;parameters.tDeja=1;parameters.xDeja=2;
        control::EngineInput input;control::EngineOutput output;for(unsigned i=0;i<2048;++i)engine.process(parameters,input,output);}
    control::RuntimeEngineState result;engine.captureRuntime(result);return result;
}
test::EditedTrace timeline(unsigned rate,unsigned trial,unsigned partition,bool captured,bool fresh,unsigned frames){
    auto source=sourceAudio();auto identified=state::identifyAudio(source);REQUIRE(identified.status);const auto identity=identified.identity;
    sample::SampleAsset asset(identity,{},std::move(source.pcm));auto patch=test::defaultPatch(asset);REQUIRE(state::equalSlices(identity,patch.region,16,patch.slices));
    for(unsigned lane=0;lane<3;++lane){
        REQUIRE(plugin::setParameter(patch.controls,*plugin::laneParameter(lane,plugin::LaneField::Enabled),1));
        REQUIRE(plugin::setParameter(patch.controls,*plugin::laneParameter(lane,plugin::LaneField::Length),.1));
        REQUIRE(plugin::setParameter(patch.controls,*plugin::laneParameter(lane,plugin::LaneField::Transpose),double(int(trial)%5-2)*6));
        REQUIRE(plugin::setParameter(patch.controls,*plugin::laneParameter(lane,plugin::LaneField::ReverseAmount),(trial%3)*.5));
    }
    control::ClockBridge bridge;REQUIRE(bridge.prepare(rate,42+trial));
    auto restart=restartState(42+trial,captured);REQUIRE(bridge.setRestart(restart));bridge.start();
    dsp::VoicePool voices;dsp::OutputStage output;REQUIRE(output.prepare(rate));
    test::EditedTrace result;result.audio.resize(frames);result.decisions.reserve(65536);
    struct Context {state::PatchState& patch;sample::SampleAsset& asset;dsp::VoicePool& voices;test::EditedTrace& result;unsigned rate,frame{};bool valid=true;} context{patch,asset,voices,result,rate};
    control::ControlSink sink{&context,[](void* p,const control::ControlDelivery& delivery) noexcept{
        auto& c=*static_cast<Context*>(p);std::array<double,3> x{};for(unsigned lane=0;lane<3;++lane)x[lane]=delivery.frame.volts[lane];
        for(unsigned lane=0;lane<3;++lane)if(delivery.rising[lane])if(auto event=control::mapEvent(c.patch,{0,1},lane,x)){
            event->ordinal=delivery.frame.ordinal;event->dueSample=delivery.frame.dueSample;
            if(c.result.decisions.size()==c.result.decisions.capacity()){c.valid=false;return;}
            auto admission=c.voices.start(c.asset,*event,c.rate);c.valid&=admission!=dsp::VoiceAdmission::Invalid;
            c.result.decisions.push_back({*event,admission,c.frame});
        }
    }};
    control::EngineParameters controls;controls.rate=24;controls.model=trial%7;controls.tDeja=trial%3;controls.xDeja=(trial/3)%3;controls.deja=.5;controls.xClock=trial%5;
    unsigned at=0,random=19+trial;double destination=0;unsigned start=0;bool okay=true;test::resetGuards();
    {test::RealtimeScope guard;while(at<frames){random=random*1664525u+1013904223u;auto count=std::min(partition?partition:1+random%2048,frames-at);okay&=bridge.process({},sink);
        for(unsigned n=0;n<count;++n,++at){
            // Four equal spans: initial start, loop destination, seek, stop/start.
            if(at==frames/4 || at==frames/2 || at==3*frames/4){
                destination=at==frames/4?8:at==frames/2?3.25:0;start=at;
                voices.releaseAll(5);bridge.stop();bridge.start(!fresh);
                controls.rate=at==frames/4?-12:at==frames/2?36:0;
                okay&=plugin::setParameter(patch.controls,*plugin::laneParameter(1,plugin::LaneField::Transpose),at==frames/2?7.37:-12);
            }
            context.frame=at;control::HostControlSample input;input.ppq=destination+(at-start)*2./rate;input.beatsPerSample=2./rate;input.parameters=controls;
            okay&=bridge.advance(input,sink);result.audio[at]=output.process64(voices.render());
        }
    }bridge.saveEngine(result.engine);result.drops=voices.overloads();}
    REQUIRE(okay && context.valid && test::guardCounts().clean() && !result.decisions.empty() && result.drops==0);return result;
}
double compare(const test::EditedTrace& a,const test::EditedTrace& b){
    REQUIRE(a.decisions==b.decisions && a.engine==b.engine && a.drops==b.drops && a.audio.size()==b.audio.size());
    double error=0;for(unsigned i=0;i<a.audio.size();++i)for(unsigned ch=0;ch<2;++ch){REQUIRE(std::isfinite(b.audio[i][ch]));error=std::max(error,std::abs(a.audio[i][ch]-b.audio[i][ch]));}
    REQUIRE(error<=1e-5);return error;
}
void writeTrace(const std::filesystem::path& path,const test::EditedTrace& trace){
    std::ofstream out(path.string()+"-decisions.csv");REQUIRE(out);out<<"frame,ordinal,lane,x,slice,begin,end,semitones,reverse\n"<<std::setprecision(17);
    for(auto& d:trace.decisions){auto& e=d.event;out<<d.frame<<','<<e.ordinal<<','<<e.lane<<','<<e.x<<','<<e.slice<<','<<e.begin<<','<<e.end<<','<<e.semitones<<','<<e.reverse<<'\n';}out.close();REQUIRE(out);
    // Host is pinned little-endian arm64; hash all compared f64 stereo frames.
    static_assert(std::endian::native==std::endian::little);
    std::array<unsigned char,CC_SHA256_DIGEST_LENGTH> digest{};CC_SHA256(trace.audio.data(),CC_LONG(trace.audio.size()*sizeof(trace.audio[0])),digest.data());
    std::ofstream hash(path.string()+"-audio.sha256");for(auto byte:digest)hash<<std::hex<<std::setw(2)<<std::setfill('0')<<unsigned(byte);hash<<'\n';REQUIRE(hash.good());
}
}
int main(int argc,char** argv){const bool qualification=argc>1 && std::string(argv[1])=="qualify";std::filesystem::path directory=argc>2?argv[2]:"";
    int failures=0;
    failures+=test::run("actual capture supplies the complete restart archive for controlled renders",[]{
        test::PatternHost f;f.process(1024);f.process(0,false);auto before=f.save();REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);
        auto captured=f.save();REQUIRE(captured.captured.present && captured.captured.restart==before.working.engine);
    });
    failures+=test::run("captured and initial restart timelines are partition invariant with Fresh isolated",[&]{
        if(!directory.empty())std::filesystem::create_directories(directory);
        if(!directory.empty()){
            auto source=sourceAudio();auto identified=state::identifyAudio(source);REQUIRE(identified.status);
            std::ofstream fixture(directory/"fixture.json");REQUIRE(fixture);
            fixture<<"{\n  \"schema\": 1,\n  \"decoder\": \"source-generated-cpp-sin/1\",\n  \"rate\": 48000,\n  \"frames\": 48000,\n  \"channels\": 2,\n  \"storage\": \"float32\",\n  \"recipe\": \"L=float(0.35*sin(2*pi*220*i/48000)), R=float(0.3*sin(2*pi*331*i/48000)), i=0..47999\",\n  \"canonical_audio_id_sha256\": \"";
            for(auto byte:identified.identity.audio)fixture<<std::hex<<std::setw(2)<<std::setfill('0')<<unsigned(byte);
            fixture<<"\"\n}\n";REQUIRE(fixture.good());
        }
        std::ofstream summary;if(!directory.empty()){summary.open(directory/"summary.csv");summary<<"rate,trial,frames,captured,fresh,decisions,max_audio_error,max_event_error_samples\n";}
        for(unsigned rate:{44100,48000,88200,96000,176400,192000}){if(!qualification && rate!=48000)continue;
            for(unsigned trial=0;trial<(qualification?10u:1u);++trial){const bool captured=trial%2==0,fresh=trial>=8;const unsigned frames=qualification?32*rate:rate;
                auto expected=timeline(rate,trial,64,captured,fresh,frames);double error=0;
                for(unsigned partition:{1,7,128,512,65536,0})error=std::max(error,compare(expected,timeline(rate,trial,partition,captured,fresh,frames)));
                if(!qualification){auto evolving=timeline(rate,trial,128,captured,true,frames);REQUIRE(evolving.engine!=expected.engine);}
                std::cout<<"CAPTURE_REPLAY rate="<<rate<<" trial="<<trial<<" frames="<<frames<<" captured="<<captured<<" fresh="<<fresh<<" decisions="<<expected.decisions.size()<<" max_error="<<error<<" event_error=0\n";
                if(summary.is_open()){summary<<rate<<','<<trial<<','<<frames<<','<<captured<<','<<fresh<<','<<expected.decisions.size()<<','<<error<<",0\n";writeTrace(directory/('r'+std::to_string(rate)+"-trial"+std::to_string(trial)),expected);}
            }
        }
    });
    return failures?1:0;
}
