// SPDX-License-Identifier: AGPL-3.0-only
#include "PatternFixture.h"
#include "plugin/Vst3Controller.h"
#include "public.sdk/source/vst/vstpresetfile.h"
using namespace marbls;using namespace Steinberg;using namespace Steinberg::Vst;
namespace {
class Handler final:public FObject,public IComponentHandler {
public:
    unsigned edits=0;
    tresult PLUGIN_API beginEdit(ParamID) override{++edits;return kResultOk;}
    tresult PLUGIN_API performEdit(ParamID,ParamValue) override{++edits;return kResultOk;}
    tresult PLUGIN_API endEdit(ParamID) override{++edits;return kResultOk;}
    tresult PLUGIN_API restartComponent(int32) override{return kResultOk;}
    DEFINE_INTERFACES DEF_INTERFACE(IComponentHandler) END_DEFINE_INTERFACES(FObject)
    REFCOUNT_METHODS(FObject)
};
struct Connected {
    HostApplication app;
    IPtr<IPluginFactory> factory=owned(GetPluginFactory());
    test::Vst3Harness host{*factory,test::processorClass()};
    IPtr<Handler> handler=owned(new Handler);
    IPtr<plugin::Vst3Controller> controller=owned(new plugin::Vst3Controller);
    IPtr<IConnectionPoint> peer;
    Connected(){
        REQUIRE(controller->initialize(&app)==kResultOk && controller->setComponentHandler(handler)==kResultOk);
        IConnectionPoint* p=nullptr;REQUIRE(host.component().queryInterface(IConnectionPoint::iid,reinterpret_cast<void**>(&p))==kResultOk);peer=owned(p);
        REQUIRE(peer->connect(controller)==kResultOk && controller->connect(peer)==kResultOk);
    }
    ~Connected(){controller->disconnect(peer);peer->disconnect(controller);controller->setComponentHandler(nullptr);controller->terminate();}
};
class FragmentStream final:public FObject,public IBStream {
    const std::vector<std::uint8_t>& bytes;std::size_t position=0;
public:
    unsigned maximumRequest=0;
    explicit FragmentStream(const std::vector<std::uint8_t>& data):bytes(data){}
    tresult PLUGIN_API read(void* buffer,int32 requested,int32* actual) override{
        if(actual)*actual=0;if(!buffer || requested<0)return kInvalidArgument;
        maximumRequest=std::max(maximumRequest,unsigned(requested));
        const auto count=std::min<std::size_t>({std::size_t(requested),3,bytes.size()-position});
        std::copy_n(bytes.data()+position,count,static_cast<std::uint8_t*>(buffer));position+=count;
        if(actual)*actual=count;return count?kResultOk:kResultFalse;
    }
    tresult PLUGIN_API write(void*,int32,int32*) override{return kNotImplemented;}
    tresult PLUGIN_API seek(int64,int32,int64*) override{return kNotImplemented;}
    tresult PLUGIN_API tell(int64* p) override{if(!p)return kInvalidArgument;*p=position;return kResultOk;}
    DEFINE_INTERFACES DEF_INTERFACE(IBStream) END_DEFINE_INTERFACES(FObject)
    REFCOUNT_METHODS(FObject)
};
tresult controllerLoad(Connected& target,const std::vector<std::uint8_t>& bytes){
    MemoryStream stream(const_cast<std::uint8_t*>(bytes.data()),bytes.size());return target.controller->setComponentState(&stream);
}
void requireControls(Connected& target,const plugin::ParameterValues& expected){
    for(std::size_t i=0;i<plugin::parameterCount;++i)
        REQUIRE(target.controller->getParamNormalized(plugin::parameters()[i].id)==*plugin::toNormalized(plugin::parameters()[i].id,expected.values[i]));
}
}
int main(){int failures=0;
    for(bool reinitialize:{false,true})failures+=test::run("SDK preset container restores bypass after reinitialize="+std::to_string(reinitialize),[=]{
        Connected target;
        if(reinitialize){auto old=test::session(target.host.component());
            REQUIRE(target.host.component().terminate()==kResultOk);REQUIRE(target.host.component().initialize(&target.app)==kResultOk);
            REQUIRE(test::session(target.host.component())!=old);test::OwnedWave source;
            REQUIRE(old->requestImport(source.path)==0);test::import(test::session(target.host.component()),source.path);
            REQUIRE(target.peer->connect(target.controller)==kResultOk && target.controller->connect(target.peer)==kResultOk);
            REQUIRE(target.controller->session()==test::session(target.host.component()));
        }
        target.host.prepare(48000,128,kSample64);
        auto flush=[&](double value){ParameterChanges changes;int32 index=0;auto* queue=changes.addParameterData(0x205,index);
            REQUIRE(queue && queue->addPoint(0,value,index)==kResultOk);
            REQUIRE(target.controller->setParamNormalized(0x205,value)==kResultOk);
            target.host.data().inputParameterChanges=&changes;REQUIRE(target.host.process(0)==kResultOk);
            target.host.data().inputParameterChanges=nullptr;
            REQUIRE(test::saved(target.host).controls.values[*plugin::parameterIndex(0x205)]==value);
        };
        flush(1);MemoryStream preset;
        REQUIRE(PresetFile::savePreset(&preset,test::processorClass(),&target.host.component(),target.controller,nullptr,0));
        flush(0);REQUIRE(preset.seek(0,IBStream::kIBSeekSet,nullptr)==kResultOk);
        REQUIRE(PresetFile::loadPreset(&preset,test::processorClass(),&target.host.component(),target.controller));
        REQUIRE(target.controller->getParamNormalized(0x205)==1 && test::saved(target.host).controls.values[*plugin::parameterIndex(0x205)]==1);
        REQUIRE(target.handler->edits==0);
    });
    for(bool capture:{false,true})for(bool fresh:{false,true})for(unsigned rate:{48000,96000})
        failures+=test::run("processing setup retains engine and restart: capture="+std::to_string(capture)+" fresh="+std::to_string(fresh)+" rate="+std::to_string(rate),[&]{
            test::PatternHost f;f.process(512);f.process(0,false);
            if(capture){REQUIRE(f.service->capturePattern().status==state::AcceptStatus::Accepted);f.process(0,false);}
            REQUIRE(f.service->newPattern().status==state::AcceptStatus::Accepted);f.process(0,false);
            f.edit(0x201,fresh?1:0);f.edit(0x100,12);f.process(1024);f.process(0,false);
            const auto before=f.save();
            test::BoundaryProbe probe;struct ResetProbe{test::Vst3Harness& h;~ResetProbe(){h.setProbe(nullptr);}} reset{*f.host};
            test::resetGuards();f.host->setProbe(&probe);f.host->prepare(rate,65536,kSample64);f.rate=rate;f.process(0,false);
            const auto stopped=f.save();REQUIRE(stopped.working.engine==before.working.engine);
            REQUIRE(stopped.working.bridge.hostRate==rate && stopped.working.bridge.latency==(5*rate+31999)/32000);
            REQUIRE(stopped.working.bridge.hostSample==0 && stopped.working.bridge.delayCount==0 && !stopped.working.beat.running);
            f.position=0;f.process(0);const auto restarted=f.save();
            const auto& expected=fresh?before.working.engine:capture?before.captured.restart:before.working.initialRestart;
            REQUIRE(restarted.working.engine==test::rebased(expected));
            REQUIRE(restarted.captured==before.captured && restarted.controls==before.controls && restarted.sample==before.sample);
            REQUIRE(restarted.working.beat.random==(fresh?before.working.beat.random:capture?before.captured.beatRestart:before.working.initialBeat));
            REQUIRE(f.host->processor().getLatencySamples()==(5*rate+31999)/32000);
            REQUIRE(test::guardCounts().clean());f.host->setProbe(nullptr);
        });
    failures+=test::run("component state restores all controller parameters without an editor or audio callback",[]{
        Connected target;auto patch=std::make_unique<state::PatchState>(test::saved(target.host));
        for(const auto& p:plugin::parameters())REQUIRE(plugin::setParameter(patch->controls,p.id,p.defaultValue==p.maximum?p.minimum:p.maximum));
        auto bytes=test::encoded(*patch);MemoryStream component(bytes.data(),bytes.size());
        REQUIRE(target.host.component().setState(&component)==kResultOk);const auto before=test::saved(target.host);
        REQUIRE(controllerLoad(target,bytes)==kResultOk);requireControls(target,patch->controls);
        REQUIRE(target.handler->edits==0 && test::saved(target.host)==before);
    });
    failures+=test::run("controller handles bounded short reads without changing processor state",[]{
        Connected target;auto patch=std::make_unique<state::PatchState>(test::saved(target.host));
        REQUIRE(plugin::setParameter(patch->controls,0x100,12));const auto bytes=test::encoded(*patch);const auto before=test::saved(target.host);
        IPtr<FragmentStream> stream=owned(new FragmentStream(bytes));REQUIRE(target.controller->setComponentState(stream)==kResultOk);
        requireControls(target,patch->controls);REQUIRE(stream->maximumRequest<=65536 && test::saved(target.host)==before && target.handler->edits==0);
    });
    failures+=test::run("invalid and unsupported component states preserve both processor and controller values",[]{
        Connected target;auto patch=std::make_unique<state::PatchState>(test::saved(target.host));REQUIRE(plugin::setParameter(patch->controls,0x100,12));
        const auto bytes=test::encoded(*patch);REQUIRE(controllerLoad(target,bytes)==kResultOk);const auto before=test::saved(target.host);
        std::vector<std::vector<std::uint8_t>> invalid{{},{bytes.begin(),bytes.begin()+19}};
        invalid.push_back(bytes);invalid.back().back()^=1;
        for(unsigned version:{0,1,2,4}){invalid.push_back(bytes);test::put32(invalid.back(),8,version);}
        invalid.push_back(bytes);test::put32(invalid.back(),12,state::maxPayloadBytes+1);
        invalid.push_back(bytes);invalid.back().push_back(0);
        patch->working.bridge.partialCount=1;invalid.push_back(test::encoded(*patch));
        REQUIRE(target.controller->setComponentState(nullptr)!=kResultOk);
        for(const auto& data:invalid){
            REQUIRE(controllerLoad(target,data)!=kResultOk);requireControls(target,patch->controls);
            MemoryStream stream(const_cast<std::uint8_t*>(data.data()),data.size());REQUIRE(target.host.component().setState(&stream)!=kResultOk);
            REQUIRE(test::saved(target.host)==before && target.handler->edits==0);
        }
    });
    return failures?1:0;
}
