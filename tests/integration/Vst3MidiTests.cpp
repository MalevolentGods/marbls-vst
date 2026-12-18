// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginFixture.h"
#include "StateFixture.h"
#include "PatternFixture.h"
#include "PlaybackFixture.h"
#include "../reference/ReferenceRun.h"
#include "plugin/AutomationTimeline.h"
#include <climits>
#include "public.sdk/source/vst/hosting/eventlist.h"
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
struct RawQueue:ParameterValueQueue {
    explicit RawQueue(ParamID id):ParameterValueQueue(id){}
    std::vector<std::pair<int32,double>> points;
    int32 PLUGIN_API getPointCount() override{return int32(points.size());}
    tresult PLUGIN_API getPoint(int32 i,int32& offset,ParamValue& value) override{
        if(i<0 || std::size_t(i)>=points.size())return kResultFalse;offset=points[i].first;value=points[i].second;return kResultOk;
    }
};
struct RawChanges:ParameterChanges {
    std::vector<std::unique_ptr<RawQueue>> queues;
    int32 PLUGIN_API getParameterCount() override{return int32(queues.size());}
    IParamValueQueue* PLUGIN_API getParameterData(int32 i) override{return queues[i].get();}
    void add(int offset,ParamID id,double value){
        for(auto& q:queues)if(q->getParameterId()==id){q->points.emplace_back(offset,value);return;}
        auto q=std::make_unique<RawQueue>(id);q->points.emplace_back(offset,value);queues.push_back(std::move(q));
    }
};
struct Note {int offset,pitch,channel;float velocity;int type=Event::kNoteOnEvent;};
struct Change {int offset;ParamID id;double normalized;};
struct Options {unsigned frames=4096,partition=4096;std::vector<Change> changes;bool context=true;int panicAt=-1,restoreAt=-1,stopAt=-1;bool pausedFlush=false;};
struct Result {std::vector<std::array<double,2>> audio;std::unique_ptr<state::PatchState> patch;plugin::EditorTelemetry telemetry;};
Result render(std::string_view source,std::span<const Note> notes,unsigned enabled=7,unsigned rate=48000,Options options={}){
    test::Vst3Harness host(*GetPluginFactory(),test::processorClass());auto service=test::session(host.component());
    auto initial=std::make_unique<state::PatchState>(test::saved(host));control::MarblesEngine engine;engine.init(42);
    initial->working.engine=initial->working.initialRestart=test::coreArchive(engine);initial->working.latestSeed=42;initial->working.seedSequence=7;
    auto bytes=test::encoded(*initial);MemoryStream stream(bytes.data(),bytes.size());REQUIRE(host.component().setState(&stream)==kResultOk);
    host.prepare(rate,65536,kSample64);REQUIRE(host.process(0)==kResultOk);test::import(service,source);REQUIRE(host.process(0)==kResultOk);
    AudioBusBuffers empty{};
    auto* stereo=host.data().outputs;
    if(options.pausedFlush){
        REQUIRE(host.processor().setProcessing(false)==kResultOk);
        host.data().outputs=&empty;
    }
    REQUIRE(service->edit(0x200,1).status==state::AcceptStatus::Accepted);REQUIRE(host.process(0)==kResultOk);
    if(options.pausedFlush){
        host.data().outputs=stereo;
        REQUIRE(host.processor().setProcessing(true)==kResultOk);
    }
    for(unsigned lane=0;lane<3;++lane){REQUIRE(service->edit(*plugin::laneParameter(lane,plugin::LaneField::Enabled),(enabled>>lane)&1).status==state::AcceptStatus::Accepted);REQUIRE(host.process(0)==kResultOk);}
    Result result;result.audio.resize(options.frames);
    test::BoundaryProbe probe;struct Clear{test::Vst3Harness& host;~Clear(){host.setProbe(nullptr);}} clear{host};host.setProbe(&probe);
    for(unsigned start=0;start<options.frames;){const auto count=std::min(options.partition,options.frames-start);
        EventList events(std::max<unsigned>(50,notes.size())),output;for(const auto& note:notes)if(note.offset>=int(start) && note.offset<int(start+count)){
            Event e{};e.type=note.type;e.sampleOffset=note.offset-int(start);e.noteOn.channel=note.channel;e.noteOn.pitch=note.pitch;e.noteOn.velocity=note.velocity;e.noteOn.noteId=-1;REQUIRE(events.addEvent(e)==kResultOk);}
        RawChanges automation;
        for(auto change:options.changes)if(change.offset>=int(start) && change.offset<int(start+count)){
            automation.add(change.offset-int(start),change.id,change.normalized);}
        if(int(start)==options.panicAt)service->panic();
        if(int(start)==options.restoreAt){auto saved=test::saved(host);auto bytes=test::encoded(saved);MemoryStream stream(bytes.data(),bytes.size());REQUIRE(host.component().setState(&stream)==kResultOk);}
        auto context=test::context(start,rate,options.stopAt>=0 && int(start)<options.stopAt);host.data().processContext=options.context?&context:nullptr;
        host.data().inputEvents=&events;host.data().outputEvents=&output;host.data().inputParameterChanges=&automation;
        test::resetGuards();REQUIRE(host.process(count)==kResultOk);REQUIRE(test::guardCounts().clean() && output.getEventCount()==0);
        for(unsigned i=0;i<count;++i)for(unsigned c=0;c<2;++c){const auto value=host.sample64(c,i);REQUIRE(std::isfinite(value));result.audio[start+i][c]=value;}
        start+=count;
    }
    host.setProbe(nullptr);result.telemetry=service->editorTelemetry();
    result.patch=std::make_unique<state::PatchState>(test::saved(host));return result;
}
double energy(const Result& r){double sum=0;for(auto frame:r.audio)for(auto v:frame)sum+=v*v;return sum;}
void same(const Result& a,const Result& b){REQUIRE(energy(a)>0 && a.audio.size()==b.audio.size());for(unsigned i=0;i<a.audio.size();++i)for(unsigned c=0;c<2;++c)REQUIRE(std::abs(a.audio[i][c]-b.audio[i][c])<=1e-5);REQUIRE(a.patch->working.engine==b.patch->working.engine);}
void referenceAudio(const Result& actual,std::span<const Note> notes,unsigned rate){
    struct Group {std::uint64_t tick;unsigned mask;std::array<float,3> velocity;};
    std::vector<Group> groups;
    int last=-1;
    for(auto note:notes){unsigned lane=note.pitch==36?0:note.pitch==38?1:2;
        if(note.offset!=last){const auto desired=(std::uint64_t(note.offset)*32000+rate-1)/rate;
            groups.push_back({groups.empty()?desired:std::max(desired,groups.back().tick+1),0,{}});last=note.offset;}
        groups.back().mask|=1u<<lane;groups.back().velocity[lane]=note.velocity;
    }
    // The source uses a different signal in every slice: wrong X, timing or
    // lane routing produces a waveform difference, including during warmup.
    sample::FloatPlanes pcm;for(auto& plane:pcm)plane.resize(96000);
    for(unsigned i=0;i<96000;++i)for(unsigned c=0;c<2;++c)
        pcm[c][i]=float(std::int16_t(12000*std::sin((i+c*19)*.037)+3000*std::sin(i*.113)))/32768.f;
    sample::SampleAsset asset(actual.patch->sample,{},std::move(pcm));
    struct Start {unsigned at,lane;double velocity;std::array<double,3> x;};std::vector<Start> starts;
    reference::Session core(reference::production());reference::Parameters p;p.clock=2;p.xClock=4;
    unsigned group=0;bool previous=false;const auto delay=(5*rate+31999)/32000;
    auto host=[&](std::uint64_t tick){return (tick*rate+31999)/32000;};
    for(unsigned tick=0;host(tick+4)<actual.audio.size();tick+=5){reference::Input in;
        for(unsigned i=0;i<5;++i){bool occupied=false;for(auto g:groups)occupied|=g.tick==tick+i;
            in.t[i]=in.x[i]=occupied?3:(previous?4:0);previous=occupied;in.ppq[i]=(tick+i)/16000.;}
        const auto raw=core.process(p,in);
        for(unsigned i=0;i<5;++i)if(group<groups.size() && groups[group].tick==tick+i){const auto& g=groups[group++];
            std::array<double,3> x;for(unsigned lane=0;lane<3;++lane)x[lane]=std::bit_cast<float>(raw.volts[i][lane]);
            for(unsigned lane=0;lane<3;++lane)if(g.mask&(1u<<lane))starts.push_back({unsigned(host(tick+i)+delay),lane,g.velocity[lane],x});
        }
    }
    dsp::VoicePool voices;dsp::OutputStage output;REQUIRE(output.prepare(rate));unsigned next=0;
    for(unsigned i=0;i<actual.audio.size();++i){
        while(next<starts.size() && starts[next].at==i){auto request=starts[next++];
            auto event=control::mapEvent(*actual.patch,{0,1},request.lane,request.x,request.velocity);REQUIRE(event);
            event->source=control::EventSource::Midi;voices.start(asset,*event,rate);
        }
        const auto expected=output.process64(voices.render());
        for(unsigned c=0;c<2;++c)REQUIRE(std::abs(expected[c]-actual.audio[i][c])<=1e-5);
    }
    REQUIRE(next==starts.size() && energy(actual)>0);
}

}
int main(){std::cout<<std::unitbuf;std::cerr<<std::unitbuf;int failures=0;test::OwnedWave source;
    for(unsigned lane=0;lane<3;++lane)for(int channel=0;channel<16;++channel)failures+=test::run("stopped MIDI lane "+std::to_string(lane)+" channel "+std::to_string(channel),[&]{
        const Note note{0,std::array<int,3>{36,38,42}[lane],channel,.75f};auto result=render(source.path,{&note,1},1u<<lane);REQUIRE(energy(result)>0);
    });
    failures+=test::run("paused MIDI source edit preserves stopped first notes and velocity",[&]{
        const std::array<Note,3> notes{{{0,36,0,.25f},{512,38,0,.75f},{1024,42,0,1.f}}};
        Options paused;paused.pausedFlush=true;
        auto reference=render(source.path,notes);
        REQUIRE(energy(reference)>0);
        same(reference,render(source.path,notes,7,48000,paused));
    });
    failures+=test::run("disabled lanes unrelated pitches and zero velocity never trigger audio",[&]{
        const std::array<Note,4> notes{{{0,36,0,1},{0,38,1,0},{0,60,2,1},{1,42,3,1}}};REQUIRE(energy(render(source.path,notes,2))==0);
    });
    failures+=test::run("same timestamp duplicates use final lane velocity without an extra clock",[&]{
        const std::array<Note,3> duplicates{{{0,36,0,.2f},{0,38,2,.4f},{0,36,15,.75f}}};
        const std::array<Note,2> canonical{{{0,36,15,.75f},{0,38,2,.4f}}};same(render(source.path,duplicates),render(source.path,canonical));
    });
    failures+=test::run("native fractional velocity changes output without changing the clocked generator",[&]{
        const Note low{0,38,0,.125f},high{0,38,0,.875f};auto a=render(source.path,{&low,1}),b=render(source.path,{&high,1});
        REQUIRE(energy(a)>0 && energy(b)>energy(a));REQUIRE(a.patch->working.engine==b.patch->working.engine);
    });
    failures+=test::run("distinct timestamps colliding on the native grid are not merged",[&]{
        const std::array<Note,3> distinct{{{0,36,0,1},{1,38,0,1},{2,42,0,1}}};
        const std::array<Note,3> grouped{{{0,36,0,1},{0,38,0,1},{0,42,0,1}}};
        auto a=render(source.path,distinct,7,192000),b=render(source.path,grouped,7,192000);
        REQUIRE(energy(a)>0 && energy(b)>0);REQUIRE(a.patch->working.engine!=b.patch->working.engine);
    });

    for(unsigned rate:{44100u,48000u,88200u,96000u,176400u,192000u})failures+=test::run("MIDI partition equivalence and absent Host context "+std::to_string(rate),[&]{
        std::vector<Note> notes;for(int i=0;i<60;++i)notes.push_back({i<20?i:i*53,38,i%16,.125f+float(i%7)/8});
        const auto expected=render(source.path,notes,7,rate);
        for(unsigned size:{1u,7u,64u,257u}){Options o;o.partition=size;o.context=false;same(expected,render(source.path,notes,7,rate,o));}
    });
    failures+=test::run("note off never shortens MIDI one shots",[&]{
        const std::array<Note,2> notes{{{0,38,0,.75f},{100,38,0,0,Event::kNoteOffEvent}}};
        same(render(source.path,std::span(notes).first(1)),render(source.path,notes));
    });
    failures+=test::run("full automation budget drops MIDI with visible overload",[&]{
        Options o;for(int i=0;i<960;++i)o.changes.push_back({0,0x100,.5});
        const Note note{0,38,0,1};const auto result=render(source.path,{&note,1},7,48000,o);
        REQUIRE(energy(result)==0 && result.telemetry.overloads>0);
    });
    failures+=test::run("one remaining shared slot accepts one clock and drops the next",[&]{
        Options o;for(int i=0;i<959;++i)o.changes.push_back({0,0x100,.5});
        const std::array<Note,2> notes{{{0,38,0,.75f},{1,36,0,.75f}}};
        const auto result=render(source.path,notes,7,48000,o);
        same(result,render(source.path,std::span(notes).first(1),7,48000,o));REQUIRE(result.telemetry.overloads>0);
    });
    failures+=test::run("MIDI mapped pitch latches at delivered frame after automation",[&]{
        const Note note{0,38,0,.75f};Options a,b;a.changes={{8,0x325,.75}};b.changes={{0,0x325,.75}};
        same(render(source.path,{&note,1},7,48000,a),render(source.path,{&note,1},7,48000,b));
    });
    failures+=test::run("bypass suppresses equal timestamp note and flushes delayed request",[&]{
        const Note note{0,38,0,1};Options o;o.changes={{0,0x205,1},{32,0x205,0}};
        REQUIRE(energy(render(source.path,{&note,1},7,48000,o))==0);
        o.changes={{1,0x205,1},{32,0x205,0}};REQUIRE(energy(render(source.path,{&note,1},7,48000,o))==0);
    });
    failures+=test::run("switch to Host flushes delayed MIDI and switch back has no stale note",[&]{
        const Note note{0,38,0,1};Options o;o.changes={{1,0x200,0},{32,0x200,1}};
        REQUIRE(energy(render(source.path,{&note,1},7,48000,o))==0);
    });
    failures+=test::run("original t gates never add MIDI audio",[&]{
        test::OwnedWave shortSource(8192,-4096,1600);const Note note{0,38,0,1};auto result=render(shortSource.path,{&note,1});
        REQUIRE(energy(result)>0);for(unsigned i=200;i<result.audio.size();++i)REQUIRE(result.audio[i]==std::array<double,2>{});
    });

    failures+=test::run("SDK output follows production X at delivered clock frames",[&]{
        test::OwnedWave patterned;
        {std::fstream file(patterned.path,std::ios::binary|std::ios::in|std::ios::out);REQUIRE(file);file.seekp(44);
            for(unsigned i=0;i<96000;++i)for(unsigned c=0;c<2;++c){const auto v=std::uint16_t(std::int16_t(12000*std::sin((i+c*19)*.037)+3000*std::sin(i*.113)));
                file.put(char(v));file.put(char(v>>8));}file.close();REQUIRE(file);}
        const std::array<Note,9> notes{{{0,36,0,.125f},{0,38,1,.75f},{1,42,0,.5f},{2,38,0,.875f},
            {3,36,0,.625f},{400,42,0,.5f},{700,36,0,.25f},{1100,38,0,.75f},{1700,42,0,.5f}}};
        for(unsigned rate:{44100u,48000u,88200u,96000u,176400u,192000u})referenceAudio(render(patterned.path,notes,7,rate),notes,rate);
    });
    failures+=test::run("joint admission preserves earliest timestamps and all equal-time lane velocities",[]{
        plugin::AutomationTimeline timeline;RawChanges automation;
        for(int i=0;i<960;++i)automation.add(i+1,0x100,.5);
        EventList events(2880);for(int i=0;i<3;++i){Event e{};e.type=Event::kNoteOnEvent;e.sampleOffset=0;e.noteOn.pitch=std::array<int,3>{36,38,42}[i];e.noteOn.velocity=.25f*(i+1);REQUIRE(events.addEvent(e)==kResultOk);}
        REQUIRE(timeline.admit(&automation,4096,960,&events));REQUIRE(timeline.used()==959 && timeline.midi().remaining()==1 && timeline.dropped()==1);
        const auto group=timeline.midi().at(0);REQUIRE(group.mask==7 && group.velocity==std::array<float,3>{.25f,.5f,.75f});
        // Existing queued clocks reserve the same pool across the next block.
        REQUIRE(timeline.admit(&automation,4096,1,&events));REQUIRE(timeline.used()==0 && timeline.midi().remaining()==1 && timeline.dropped()==960);
    });
    failures+=test::run("hostile event counts have a fixed enumeration bound and visible drops",[]{
        struct Flood:EventList {
            unsigned reads{};int32 PLUGIN_API getEventCount() override{return INT_MAX;}
            tresult PLUGIN_API getEvent(int32 i,Event& event) override{
                ++reads;event={};event.type=Event::kNoteOnEvent;event.sampleOffset=0;event.noteOn.pitch=60;event.noteOn.velocity=1;return kResultOk;
            }
        } events;
        plugin::AutomationTimeline timeline;test::resetGuards();bool okay;
        {test::RealtimeScope scope;okay=timeline.admit(nullptr,64,960,&events);}
        REQUIRE(okay && test::guardCounts().clean());REQUIRE(events.reads==plugin::MidiInput::maxReads && timeline.dropped()>0 && !timeline.midi().remaining());
    });

    failures+=test::run("Panic and transport stop discard pending clocks but permit later notes",[&]{
        const std::array<Note,3> notes{{{0,38,0,1},{1,36,0,1},{4,42,0,.5f}}};
        for(bool panic:{false,true}){Options o;o.partition=1;if(panic)o.panicAt=1;else o.stopAt=1;
            auto silent=render(source.path,std::span(notes).first(2),7,48000,o);REQUIRE(energy(silent)==0);
            auto resumed=render(source.path,notes,7,48000,o);REQUIRE(energy(resumed)>0);
        }
    });
    failures+=test::run("state roundtrip retains partial external flags but never restores incoming notes",[&]{
        const Note note{0,38,0,1};Options o;o.partition=1;o.restoreAt=1;
        REQUIRE(energy(render(source.path,{&note,1},7,48000,o))==0);
    });
    failures+=test::run("running MIDI Capture waits for the complete native boundary",[]{
        test::PatternHost f;f.edit(0x200,1);f.process(1);
        REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);f.process(1);
        REQUIRE(!f.save().captured.present);f.process(6);REQUIRE(f.save().captured.present);
    });
    return failures?1:0;
}
