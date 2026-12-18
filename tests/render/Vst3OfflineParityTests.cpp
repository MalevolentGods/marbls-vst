// SPDX-License-Identifier: AGPL-3.0-only
#include "PatternFixture.h"
#include "control/BeatScheduler.h"
#include "plugin/Vst3Processor.h"
#include <CommonCrypto/CommonDigest.h>
#include <iomanip>
#include "public.sdk/source/vst/hosting/eventlist.h"
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
struct Render {std::vector<plugin::EventObservation> events;bool traceOverflow{};std::vector<std::array<double,2>> audio;std::unique_ptr<state::PatchState> patch;};
double gainAt(int frame,unsigned total=4096){const int middle=int(total/2)-1;return frame<=middle?.8+(.4-.8)*(frame+1)/double(total/2):.4+(.6-.4)*(frame-middle)/double(total-total/2);}
Render render(std::span<const std::uint8_t> bytes,unsigned rate,int mode,unsigned partition,bool midi,bool manualLoop=false,unsigned total=4096,unsigned loopFrames=1024){
    auto processor=owned(new plugin::Vst3Processor);test::Vst3Harness host(static_cast<IComponent*>(processor.get()));MemoryStream stream(const_cast<std::uint8_t*>(bytes.data()),bytes.size());
    REQUIRE(host.component().setState(&stream)==kResultOk);
    Render result;result.events.reserve(65536);
    REQUIRE(processor->setEventObserver({&result,[](void* context,const plugin::EventObservation& event) noexcept{
        auto& r=*static_cast<Render*>(context);if(r.events.size()==r.events.capacity()){r.traceOverflow=true;return;}r.events.push_back(event);
    }}));
    host.prepare(rate,65536,kSample64,mode);
    test::BoundaryProbe probe;struct Clear{test::Vst3Harness& h;~Clear(){h.setProbe(nullptr);}} clear{host};host.setProbe(&probe);
    result.audio.resize(total);unsigned random=19;
    for(unsigned at=0;at<total;){random=random*1664525u+1013904223u;
        auto frames=std::min(partition?partition:1+random%257,total-at);
        if(manualLoop)frames=std::min(frames,loopFrames-at%loopFrames);
        auto context=test::context(at,rate,true);context.projectTimeMusic=(at%loopFrames)*2./rate;
        context.state|=ProcessContext::kCycleActive|ProcessContext::kCycleValid;context.cycleStartMusic=0;context.cycleEndMusic=loopFrames*2./rate;
        host.data().processContext=&context;
        if(manualLoop && at && at%loopFrames==0){context.state&=~ProcessContext::kPlaying;host.data().inputEvents=nullptr;host.data().inputParameterChanges=nullptr;
            REQUIRE(host.process(0)==kResultOk);context.state|=ProcessContext::kPlaying;}
        ParameterChanges changes;int32 index;auto* gain=changes.addParameterData(0x202,index);REQUIRE(gain);
        const auto middle=total/2-1;
        if(at<=middle && at+frames>middle)REQUIRE(gain->addPoint(middle-at,gainAt(middle,total),index)==kResultOk);
        REQUIRE(gain->addPoint(frames-1,gainAt(at+frames-1,total),index)==kResultOk);host.data().inputParameterChanges=&changes;
        EventList notes(64),output;
        if(midi)for(unsigned loop=at/loopFrames;loop<=(at+frames-1)/loopFrames;++loop)for(unsigned offset:{0u,1u,2u,90u,200u,600u}){
            const auto time=loop*loopFrames+offset;if(time<at || time>=at+frames)continue;
            Event e{};e.type=Event::kNoteOnEvent;e.sampleOffset=time-at;e.noteOn.pitch=38;e.noteOn.velocity=.5f;e.noteOn.noteId=-1;
            REQUIRE(notes.addEvent(e)==kResultOk);
        }
        host.data().inputEvents=&notes;host.data().outputEvents=&output;test::resetGuards();
        REQUIRE(host.process(frames)==kResultOk && test::guardCounts().clean() && output.getEventCount()==0);
        for(unsigned i=0;i<frames;++i)for(unsigned c=0;c<2;++c)result.audio[at+i][c]=host.sample64(c,i);
        at+=frames;host.data().inputParameterChanges=nullptr;host.data().inputEvents=nullptr;host.data().outputEvents=nullptr;
        // Exercise empty notifications throughout short regressions and the
        // seeded variable-block qualification. Fixed long runs cover their
        // declared partition without doubling every one-frame callback.
        if(!partition || total<=4096)REQUIRE(host.process(0)==kResultOk);
    }
    host.setProbe(nullptr);result.patch=std::make_unique<state::PatchState>(test::saved(host));host.stop();REQUIRE(processor->setEventObserver({}) && !result.traceOverflow);return result;
}
void same(const Render& a,const Render& b){
    REQUIRE(!a.events.empty() && a.events==b.events);
    REQUIRE(a.patch->working.engine==b.patch->working.engine && a.patch->controls==b.patch->controls && a.patch->captured==b.patch->captured);
    double energy=0;for(unsigned i=0;i<a.audio.size();++i)for(unsigned c=0;c<2;++c){
        REQUIRE(std::isfinite(b.audio[i][c]) && std::abs(a.audio[i][c]-b.audio[i][c])<=1e-5);energy+=b.audio[i][c]*b.audio[i][c];
    }REQUIRE(energy>0);
}
void overload(unsigned rate,std::ostream* summary=nullptr){
    test::PatternHost fixture(rate);fixture.edit(0x200,1);fixture.edit(0x327,1);
    auto ample=std::make_unique<state::PatchState>(fixture.save());
    auto constrained=std::make_unique<state::PatchState>(*ample);
    constrained->controls.values[*plugin::parameterIndex(0x32b)]=1;
    const auto fullBytes=test::encoded(*ample),limitedBytes=test::encoded(*constrained);
    const auto full=render(fullBytes,rate,kRealtime,64,true);
    const auto limited=render(limitedBytes,rate,kOffline,65536,true);
    same(limited,render(limitedBytes,rate,kRealtime,7,true));
    REQUIRE(full.patch->working.engine==limited.patch->working.engine && full.events.size()==limited.events.size());
    unsigned dropped=0;double peak=0;
    for(unsigned i=0;i<full.events.size();++i){
        auto expected=full.events[i].event;expected.polyphony=1;
        REQUIRE(expected==limited.events[i].event && full.events[i].renderedFrame==limited.events[i].renderedFrame);
        dropped+=limited.events[i].admission==dsp::VoiceAdmission::Full;
    }
    for(const auto& frame:limited.audio)for(auto value:frame){REQUIRE(std::isfinite(value) && std::abs(value)<=1);peak=std::max(peak,std::abs(value));}
    REQUIRE(dropped>0 && peak>0);
    if(summary)*summary<<rate<<','<<limited.events.size()<<','<<dropped<<','<<std::setprecision(17)<<peak<<",exact,0\n";
}
void impulse(unsigned rate){
    test::OwnedWave source(0,0);
    {std::fstream stream(source.path,std::ios::in|std::ios::out|std::ios::binary);stream.seekp(44+32*4);
        const std::array<char,4> sample{0,32,0,32};stream.write(sample.data(),sample.size());REQUIRE(stream.good());}
    test::PatternHost fixture(rate);test::import(fixture.service,source.path);fixture.process(0,false);
    fixture.edit(0x200,1);fixture.edit(0x323,0);fixture.edit(0x324,0);fixture.edit(0x203,1);
    const auto bytes=test::encoded(fixture.save());std::array<std::vector<double>,2> outputs;
    for(unsigned offline=0;offline<2;++offline){
        auto processor=owned(new plugin::Vst3Processor);test::Vst3Harness host(static_cast<IComponent*>(processor.get()));
        MemoryStream stream(const_cast<std::uint8_t*>(bytes.data()),bytes.size());REQUIRE(host.component().setState(&stream)==kResultOk);
        struct Trace{unsigned count{};std::uint64_t first{};} trace;
        REQUIRE(processor->setEventObserver({&trace,[](void* context,const plugin::EventObservation& event) noexcept{
            auto& t=*static_cast<Trace*>(context);if(!t.count++)t.first=event.renderedFrame;
        }}));
        host.prepare(rate,65536,kSample64,offline?kOffline:kRealtime);EventList events;
        Event note{};note.type=Event::kNoteOnEvent;note.noteOn.pitch=38;note.noteOn.velocity=1;note.noteOn.noteId=-1;
        REQUIRE(events.addEvent(note)==kResultOk);host.data().inputEvents=&events;
        REQUIRE(host.process(512)==kResultOk);const auto delay=host.processor().getLatencySamples();
        REQUIRE(trace.count==1 && trace.first==delay);auto& output=outputs[offline];output.resize(512);
        unsigned peak=0;for(unsigned i=0;i<512;++i){output[i]=host.sample64(0,i);REQUIRE(std::isfinite(output[i]));
            if(i<delay)REQUIRE(output[i]==0);if(std::abs(output[i])>std::abs(output[peak]))peak=i;}
        REQUIRE(std::abs(output[peak])>0 && std::abs(double(peak)-(delay+32.*rate/48000))<=1);
        host.data().inputEvents=nullptr;
        // Once the short event ends, offline tail flushing must not create
        // new Host triggers or revive the prior MIDI note.
        for(unsigned i=0;i<2;++i)REQUIRE(host.process(65536)==kResultOk);
        REQUIRE(test::energy(host,65536)==0 && trace.count==1);host.stop();REQUIRE(processor->setEventObserver({}));
    }
    REQUIRE(outputs[0]==outputs[1]);
}
}
int main(int argc,char** argv){std::cout<<std::unitbuf;int failures=0;
    if(argc>=3 && argc<=5 && std::string_view(argv[1])=="qualify")return test::run("captured 16-bar SDK replay qualification",[&]{
        const unsigned selectedRate=argc>=4?std::stoul(argv[3]):0;
        const int selectedTrial=argc==5?std::stoi(argv[4]):-1;REQUIRE(selectedTrial>=-1 && selectedTrial<10);
        REQUIRE(!selectedRate || selectedRate==44100 || selectedRate==48000 || selectedRate==88200 || selectedRate==96000 || selectedRate==176400 || selectedRate==192000);
        const std::filesystem::path directory=argv[2];REQUIRE(std::filesystem::create_directory(directory));
        test::OwnedWave source;const auto media=directory/"fixture.wav";REQUIRE(std::filesystem::copy_file(source.path,media));
        std::ofstream summary(directory/"summary.csv");REQUIRE(summary);summary<<"rate,trial,midi,fresh,frames,partition,events,max_audio_error,event_error_samples\n";
        for(unsigned rate:{44100u,48000u,88200u,96000u,176400u,192000u})for(unsigned trial=0;trial<10;++trial){
            if((selectedRate && rate!=selectedRate) || (selectedTrial>=0 && trial!=unsigned(selectedTrial)))continue;
            const bool midi=trial%2,fresh=trial>=8;test::PatternHost f(rate);test::import(f.service,media.string());f.process(0,false);
            auto initial=std::make_unique<state::PatchState>(f.save());control::MarblesEngine engine;engine.init(42+trial);
            initial->working.engine=initial->working.initialRestart=test::coreArchive(engine);initial->working.latestSeed=42+trial;initial->working.seedSequence=7;
            initial->working.beat={};initial->working.beat.random=initial->working.initialBeat=control::BeatScheduler::seeds(42+trial);
            auto initialBytes=test::encoded(*initial);MemoryStream initialStream(initialBytes.data(),initialBytes.size());REQUIRE(f.host->component().setState(&initialStream)==kResultOk);f.process(0,false);
            f.edit(0x100,36);f.edit(0x102,trial%7);f.edit(0x107,trial%3);f.edit(0x108,(trial+1)%3);f.edit(0x326,.25);f.edit(0x327,.01);
            f.process(511);f.process(0,false);REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);f.process(0,false);
            f.edit(0x200,midi?1:0);f.edit(0x201,fresh?1:0);const auto bytes=test::encoded(f.save());
            const auto stem="r"+std::to_string(rate)+"-trial"+std::to_string(trial);
            {std::ofstream stateFile(directory/(stem+".state"),std::ios::binary);stateFile.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());REQUIRE(stateFile.good());}
            std::cout<<"BEGIN rate="<<rate<<" trial="<<trial<<" frames="<<32*rate<<" MIDI="<<midi<<std::endl;
            const auto expected=render(bytes,rate,kRealtime,64,midi,false,32*rate,4*rate);
            REQUIRE(std::all_of(expected.events.begin(),expected.events.end(),[](const auto& event){return event.admission==dsp::VoiceAdmission::Started;}));
            {std::ofstream trace(directory/(stem+"-events.csv"));trace<<"host_frame,native_ordinal,lane,x,slice,begin,end,semitones,velocity,reverse,admission\n"<<std::setprecision(17);
                for(const auto& row:expected.events){const auto& e=row.event;trace<<row.renderedFrame<<','<<e.ordinal<<','<<e.lane<<','<<e.x<<','<<e.slice<<','<<e.begin<<','<<e.end<<','<<e.semitones<<','<<e.velocity<<','<<e.reverse<<','<<int(row.admission)<<'\n';}REQUIRE(trace.good());}
            std::array<unsigned char,CC_SHA256_DIGEST_LENGTH> digest{};CC_SHA256(expected.audio.data(),CC_LONG(expected.audio.size()*sizeof(expected.audio[0])),digest.data());
            {std::ofstream hash(directory/(stem+"-audio.sha256"));for(auto b:digest)hash<<std::hex<<std::setw(2)<<std::setfill('0')<<unsigned(b);hash<<'\n';REQUIRE(hash.good());}
            for(unsigned partition:{1u,7u,64u,128u,257u,512u,1024u,4096u,65536u,0u}){
                const auto actual=render(bytes,rate,kOffline,partition,midi,false,32*rate,4*rate);
                try{same(expected,actual);}catch(const std::exception& e){throw std::runtime_error(stem+" partition="+std::to_string(partition)+": "+e.what());}
                double error=0;for(unsigned i=0;i<actual.audio.size();++i)for(unsigned c=0;c<2;++c)error=std::max(error,std::abs(expected.audio[i][c]-actual.audio[i][c]));
                summary<<rate<<','<<trial<<','<<midi<<','<<fresh<<','<<32*rate<<','<<partition<<','<<actual.events.size()<<','<<std::setprecision(17)<<error<<",0\n";summary.flush();REQUIRE(summary.good());
                std::cout<<"PASS rate="<<rate<<" trial="<<trial<<" partition="<<partition<<" events="<<actual.events.size()<<" max_audio_error="<<error<<std::endl;
            }
        }
        std::ofstream pressure(directory/"overload.csv");REQUIRE(pressure);
        pressure<<"rate,events,dropped,peak,generator_progression,event_error_samples\n";
        for(unsigned rate:{44100u,48000u,88200u,96000u,176400u,192000u})if(!selectedRate || rate==selectedRate){overload(rate,&pressure);impulse(rate);}
        REQUIRE(pressure.good());
    })?1:0;
    for(unsigned rate:{44100u,48000u,88200u,96000u,176400u,192000u})for(bool midi:{false,true})
        failures+=test::run("immediate offline restore and automation partitions rate "+std::to_string(rate)+" MIDI "+std::to_string(midi),[=]{
            test::PatternHost f(rate);f.edit(0x100,36);f.edit(0x32c,1);f.edit(0x32d,.125);f.edit(0x326,.25);f.edit(0x327,.25);
            f.process(257);f.process(0,false);REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);f.process(0,false);
            f.edit(0x200,midi?1:0);const auto bytes=test::encoded(f.save());auto expected=render(bytes,rate,kRealtime,64,midi);
            for(unsigned partition:{1u,7u,128u,257u,65536u,0u})same(expected,render(bytes,rate,kOffline,partition,midi));
        });
    for(bool fresh:{false,true})failures+=test::run("MIDI cycle wraps restart at the destination within a large offline block",[=]{
        test::PatternHost f;f.edit(0x100,36);f.edit(0x326,.25);f.process(511);f.process(0,false);
        REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);f.process(0,false);f.edit(0x200,1);f.edit(0x201,fresh?1:0);
        const auto bytes=test::encoded(f.save());same(render(bytes,48000,kOffline,64,true,true),render(bytes,48000,kOffline,4096,true));
    });
    for(unsigned rate:{44100u,48000u,88200u,96000u,176400u,192000u})
        failures+=test::run("voice overload preserves actual SDK event decisions and private generator progression",[=]{overload(rate);});
    for(unsigned rate:{44100u,48000u,88200u,96000u,176400u,192000u})
        failures+=test::run("actual SDK impulse alignment and silent offline tail flushing",[=]{impulse(rate);});
    return failures?1:0;
}
