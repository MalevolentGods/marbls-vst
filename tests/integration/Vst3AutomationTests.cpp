// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginFixture.h"
#include "StateFixture.h"
#include "control/BeatScheduler.h"
#include <climits>
#include <limits>
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
struct Queue:ParameterValueQueue {
    explicit Queue(ParamID id):ParameterValueQueue(id){}
    std::vector<std::pair<int32,double>> points;
    int32 countOverride=-2;unsigned reads=0;bool unreadable=false;
    int32 PLUGIN_API getPointCount() override{return countOverride==-2?int32(points.size()):countOverride;}
    tresult PLUGIN_API getPoint(int32 index,int32& offset,ParamValue& value) override{
        ++reads;if(unreadable || index<0 || std::size_t(index)>=points.size())return kResultFalse;
        offset=points[index].first;value=points[index].second;return kResultOk;
    }
};
struct Changes:ParameterChanges {
    std::array<IParamValueQueue*,64> entries{};int32 count=0;unsigned headers=0;
    int32 PLUGIN_API getParameterCount() override{return count;}
    IParamValueQueue* PLUGIN_API getParameterData(int32 index) override{
        ++headers;return index>=0 && index<64?entries[index]:nullptr;
    }
    void add(IParamValueQueue& q){REQUIRE(count<64);entries[count++]=&q;}
};
struct Rig {
    test::Vst3Harness host{*GetPluginFactory(),test::processorClass()};
    std::shared_ptr<plugin::PluginSession> service=test::session(host.component());
    test::BoundaryProbe probe;
    Rig(){
        // Production instances intentionally choose independent seeds. Restore an
        // identical explicit initial state before comparing host partitions.
        auto initial=std::make_unique<state::PatchState>(test::saved(host));control::MarblesEngine engine;engine.init(0x13579);
        initial->working.engine=initial->working.initialRestart=test::coreArchive(engine);initial->working.latestSeed=0x13579;initial->working.seedSequence=7;
        initial->working.beat={};initial->working.beat.random=initial->working.initialBeat=control::BeatScheduler::seeds(0x13579);
        auto bytes=test::encoded(*initial);MemoryStream stream(bytes.data(),bytes.size());REQUIRE(host.component().setState(&stream)==kResultOk);
        host.prepare(48000,65536,kSample64);process(0);
    }
    ~Rig(){host.setProbe(nullptr);}
    void process(int frames,std::uint64_t position=0,bool playing=false,Changes* changes=nullptr){
        auto context=test::context(position,48000,playing);host.data().processContext=&context;host.data().inputParameterChanges=changes;
        REQUIRE(host.process(frames)==kResultOk);host.data().processContext=nullptr;host.data().inputParameterChanges=nullptr;
    }
    void edit(plugin::ParamId id,double value){REQUIRE(service->edit(id,value).status==state::AcceptStatus::Accepted);process(0);}
    void guard(){test::resetGuards();host.setProbe(&probe);}
    void clean(){host.setProbe(nullptr);REQUIRE(test::guardCounts().clean());}
};
double physical(const state::PatchState& patch,plugin::ParamId id){return patch.controls.values[*plugin::parameterIndex(id)];}
// Independent absolute curve. Every comparison encodes this same curve into the
// selected host partition, including its right edge and the implicit prior sample.
double curve(int sample,bool discrete){
    constexpr std::array<int,4> x{-1,1023,2047,4095};constexpr std::array<double,4> y{.5,.25,.75,.5};
    for(unsigned i=1;i<x.size();++i)if(sample<=x[i]){
        if(discrete)return sample==x[i]?y[i]:y[i-1];
        return y[i-1]+(y[i]-y[i-1])*double(sample-x[i-1])/double(x[i]-x[i-1]);
    }return y.back();
}
struct Render {std::vector<std::array<double,2>> audio;std::unique_ptr<state::PatchState> patch;};
Render render(std::string_view source,const plugin::Parameter& parameter,unsigned partition){
    Rig rig;test::import(rig.service,source);rig.process(0);rig.edit(0x100,48);rig.edit(0x101,2);
    for(unsigned lane=0;lane<3;++lane)rig.edit(*plugin::laneParameter(lane,plugin::LaneField::Enabled),1);
    rig.edit(parameter.id,*plugin::toPhysical(parameter.id,.5));Render result;result.audio.resize(4096);rig.guard();
    const bool discrete=parameter.choiceCount!=0;
    for(unsigned at=0;at<4096;){const unsigned frames=std::min(partition,4096-at);Queue queue(parameter.id);Changes changes;changes.add(queue);
        for(int knot:{1023,2047,4095})if(knot>=int(at) && knot<int(at+frames))queue.points.emplace_back(knot-at,curve(knot,discrete));
        if(!discrete && (queue.points.empty() || queue.points.back().first!=int(frames-1)))queue.points.emplace_back(frames-1,curve(at+frames-1,false));
        rig.process(frames,at,true,&changes);
        for(unsigned i=0;i<frames;++i)for(unsigned c=0;c<2;++c){const auto v=rig.host.sample64(c,i);REQUIRE(std::isfinite(v));result.audio[at+i][c]=v;}at+=frames;
    }
    rig.clean();result.patch=std::make_unique<state::PatchState>(test::saved(rig.host));return result;
}
void matching(const Render& a,const Render& b){
    REQUIRE(a.audio.size()==b.audio.size());double error=0;
    for(unsigned i=0;i<a.audio.size();++i)for(unsigned c=0;c<2;++c)error=std::max(error,std::abs(a.audio[i][c]-b.audio[i][c]));
    REQUIRE(error<=1e-5);REQUIRE(a.patch->controls==b.patch->controls);REQUIRE(a.patch->working.engine==b.patch->working.engine);
}
}
int main(){std::cout<<std::unitbuf;std::cerr<<std::unitbuf;int failures=0;
    for(const auto& parameter:plugin::parameters())failures+=test::run("SDK automation endpoints and empty queues for ID "+std::to_string(parameter.id),[&]{
        std::cout<<"BEGIN endpoint ID "<<parameter.id<<'\n';
        Rig rig;Queue queue(parameter.id);Changes changes;changes.add(queue);queue.points={{0,0},{17,.5},{63,1}};rig.guard();rig.process(64,0,false,&changes);rig.clean();
        auto saved=std::make_unique<state::PatchState>(test::saved(rig.host));REQUIRE(physical(*saved,parameter.id)==*plugin::toPhysical(parameter.id,1));
        REQUIRE(saved->working.bridge.automationEndpoints[*plugin::parameterIndex(parameter.id)]==1);
        queue.points.clear();rig.process(64,64,false,&changes);REQUIRE(physical(test::saved(rig.host),parameter.id)==*plugin::toPhysical(parameter.id,1));
        rig.process(64,128);REQUIRE(physical(test::saved(rig.host),parameter.id)==*plugin::toPhysical(parameter.id,1));
    });
    // A generated non-constant source makes position, pitch and reverse differences audible in the comparison.
    test::OwnedWave source;{std::fstream file(source.path,std::ios::binary|std::ios::in|std::ios::out);REQUIRE(file);file.seekp(44);
        for(unsigned frame=0;frame<96000;++frame)for(unsigned channel=0;channel<2;++channel){const auto value=std::int16_t(12000*std::sin((frame+channel*19)*.037)+3000*std::sin(frame*.113));
            file.put(char(std::uint16_t(value)));file.put(char(std::uint16_t(value)>>8));}file.close();REQUIRE(file);}
    for(const auto& parameter:plugin::parameters())failures+=test::run("absolute curve and stepped enum partition parity for ID "+std::to_string(parameter.id),[&]{
        auto reference=render(source.path,parameter,1);matching(reference,render(source.path,parameter,64));matching(reference,render(source.path,parameter,257));
    });
    failures+=test::run("event-only automation never suppresses simultaneous output gain changes",[&]{
        auto renderAudition=[&](bool ramp,bool attenuate){
            Rig rig;test::import(rig.service,source.path);rig.process(0);
            REQUIRE(rig.service->audition(0));
            Queue transpose(0x325),output(0x202);Changes changes;
            transpose.points={{0,.75}};output.points={{0,0}};
            if(ramp)transpose.points.emplace_back(511,.25);
            changes.add(transpose);
            if(attenuate)changes.add(output);
            rig.guard();rig.process(512,0,false,&changes);rig.clean();
            std::array<double,1024> audio{};
            for(int i=0;i<512;++i)for(int c=0;c<2;++c)audio[2*i+c]=rig.host.sample64(c,i);
            return std::pair{audio,test::energy(rig.host,512)};
        };
        const auto normal=renderAudition(true,false);
        const auto quiet=renderAudition(true,true);
        REQUIRE(normal==renderAudition(false,false));
        REQUIRE(quiet==renderAudition(false,true));
        REQUIRE(quiet.second>0 && quiet.second<normal.second);
    });
    failures+=test::run("accepted commands precede numeric-ID automation and Panic wins same-offset audition",[]{
        test::OwnedWave wave;Rig rig;test::import(rig.service,wave.path);rig.process(0);
        REQUIRE(rig.service->edit(0x202,-60).status==state::AcceptStatus::Accepted);
        Queue output(0x202),bypass(0x205);output.points={{0,.5}};bypass.points={{0,0}};Changes changes;changes.add(bypass);changes.add(output);
        REQUIRE(rig.service->audition(0));rig.service->panic();rig.guard();rig.process(512,0,true,&changes);rig.clean();
        REQUIRE(test::energy(rig.host,512)==0 && physical(test::saved(rig.host),0x202)==-30);
    });
    for(unsigned scenario=0;scenario<7;++scenario)failures+=test::run("bounded hostile header fail-safe "+std::to_string(scenario),[scenario]{
        Rig rig;Queue a(0x100),b(0x205);a.points={{0,.5}};b.points={{0,1}};Changes changes;changes.add(a);changes.add(b);
        switch(scenario){case 0:changes.count=INT_MAX;break;case 1:changes.count=-1;break;case 2:b.setParamID(0x100);break;
            case 3:a.setParamID(0xdead);break;case 4:changes.entries[0]=nullptr;break;case 5:a.countOverride=-1;break;case 6:b.countOverride=INT_MAX;break;}
        test::poison(rig.host,128);rig.host.data().inputParameterChanges=&changes;rig.guard();REQUIRE(rig.host.process(128)!=kResultOk);rig.clean();
        REQUIRE(changes.headers<=64 && a.reads+b.reads<=1015 && test::energy(rig.host,128)==0);
        rig.host.data().inputParameterChanges=nullptr;test::poison(rig.host,128);REQUIRE(rig.host.process(128)!=kResultOk && test::energy(rig.host,128)==0);
        rig.host.prepare(48000,65536,kSample64);rig.process(128);
    });
    for(unsigned scenario=0;scenario<7;++scenario)failures+=test::run("invalid automation points never enter the patch or DSP "+std::to_string(scenario),[scenario]{
        Rig rig;Queue queue(0x100);Changes changes;changes.add(queue);queue.points={{0,.5}};
        switch(scenario){case 0:queue.points[0].second=std::numeric_limits<double>::quiet_NaN();break;case 1:queue.points[0].second=INFINITY;break;
            case 2:queue.points[0].second=-.1;break;case 3:queue.points[0].second=1.1;break;case 4:queue.points[0].first=128;break;
            case 5:queue.points={{10,.5},{9,.2}};break;case 6:queue.unreadable=true;break;}
        rig.host.data().inputParameterChanges=&changes;rig.guard();rig.host.process(128);rig.clean();rig.host.data().inputParameterChanges=nullptr;
        const auto saved=std::make_unique<state::PatchState>(test::saved(rig.host));REQUIRE(plugin::validParameters(saved->controls));REQUIRE(physical(*saved,0x100)==0);
        REQUIRE(test::energy(rig.host,128)==0 && queue.reads<=2);
    });
    failures+=test::run("point exhaustion preserves admitted endpoints and locates bypass after ordinary queues",[]{
        Rig rig;Queue normal(0x100),bypass(0x205);for(int i=0;i<961;++i)normal.points.emplace_back(i,i==960?.9:.25);
        bypass.points={{0,1}};Changes changes;changes.add(normal);changes.add(bypass);rig.guard();rig.process(1024,0,true,&changes);rig.clean();
        auto saved=std::make_unique<state::PatchState>(test::saved(rig.host));REQUIRE(physical(*saved,0x205)==1 && physical(*saved,0x100)==-30);
        REQUIRE(normal.reads+bypass.reads<=1015 && test::energy(rig.host,1024)==0);
    });
    failures+=test::run("timestamp then numeric-ID admission is independent of host queue enumeration",[]{
        auto run=[](bool reverse){Rig rig;Queue early(0x103),late(0x100);for(int i=0;i<600;++i){early.points.emplace_back(i,.75);late.points.emplace_back(i+600,.25);}
            Changes changes;if(reverse){changes.add(late);changes.add(early);}else{changes.add(early);changes.add(late);}rig.guard();rig.process(2048,0,false,&changes);rig.clean();
            REQUIRE(early.reads+late.reads<=1015);return std::make_unique<state::PatchState>(test::saved(rig.host));};
        auto a=run(false),b=run(true);REQUIRE(a->controls==b->controls && physical(*a,0x103)==.75 && physical(*a,0x100)==-30);
    });
    failures+=test::run("equal-timestamp admission uses numeric ID and retains the last admitted duplicate",[]{
        auto run=[](bool reverse){Rig rig;Queue low(0x100),high(0x103);
            for(int i=0;i<600;++i){low.points.emplace_back(0,.75);high.points.emplace_back(0,double(i)/1024);}
            Changes changes;if(reverse){changes.add(high);changes.add(low);}else{changes.add(low);changes.add(high);}rig.guard();rig.process(64,0,false,&changes);rig.clean();
            REQUIRE(low.reads+high.reads<=1015);REQUIRE(rig.service->editorTelemetry().overloads>0);return std::make_unique<state::PatchState>(test::saved(rig.host));};
        auto a=run(false),b=run(true);REQUIRE(a->controls==b->controls && physical(*a,0x100)==30 && physical(*a,0x103)==359./1024);
    });
    failures+=test::run("zero-frame notifications apply final duplicate values without advancing the generator",[]{
        Rig rig;const auto before=std::make_unique<state::PatchState>(test::saved(rig.host));Queue queue(0x100);queue.points={{0,.25},{0,.75}};Changes changes;changes.add(queue);
        rig.guard();rig.process(0,0,false,&changes);rig.clean();const auto after=std::make_unique<state::PatchState>(test::saved(rig.host));
        REQUIRE(physical(*after,0x100)==30 && after->working.engine==before->working.engine && after->working.bridge.nativeTick==before->working.bridge.nativeTick);
    });
    failures+=test::run("zero-channel parameter flush preserves generator and still rejects missing audio channels",[]{
        Rig rig;
        auto before=test::saved(rig.host);
        Queue spread(0x109);spread.points={{0,.25},{0,0}};
        Changes changes;changes.add(spread);
        AudioBusBuffers empty{};
        auto& data=rig.host.data();
        auto* stereo=data.outputs;
        data.outputs=&empty;
        rig.guard();rig.process(0,0,false,&changes);rig.clean();
        auto after=test::saved(rig.host);
        REQUIRE(physical(after,0x109)==0 && after.working.engine==before.working.engine);
        REQUIRE(after.working.bridge.nativeTick==before.working.bridge.nativeTick);
        REQUIRE(rig.host.process(128)==kInvalidArgument);
        REQUIRE(rig.service->editorTelemetry().fault);
        data.outputs=stereo;
    });
    failures+=test::run("continuous normalized endpoints retain host precision in saved continuation",[]{
        Rig rig;constexpr double endpoint=.1234567890123456;
        for(const auto& parameter:plugin::parameters())if(!parameter.choiceCount){
            Queue queue(parameter.id);queue.points={{0,endpoint}};Changes changes;changes.add(queue);rig.process(1,0,false,&changes);
            const auto saved=std::make_unique<state::PatchState>(test::saved(rig.host));
            REQUIRE(saved->working.bridge.automationEndpoints[*plugin::parameterIndex(parameter.id)]==endpoint);
            rig.process(64);REQUIRE(test::saved(rig.host).working.bridge.automationEndpoints[*plugin::parameterIndex(parameter.id)]==endpoint);
        }
    });
    failures+=test::run("bypass on then off at one timestamp still suppresses a same-offset audition",[]{
        test::OwnedWave wave;Rig rig;test::import(rig.service,wave.path);rig.process(0);REQUIRE(rig.service->audition(0));
        Queue bypass(0x205);bypass.points={{0,1},{0,0}};Changes changes;changes.add(bypass);rig.guard();rig.process(128,0,false,&changes);rig.clean();
        REQUIRE(test::energy(rig.host,128)==0 && physical(test::saved(rig.host),0x205)==0);
    });
    return failures?1:0;
}
