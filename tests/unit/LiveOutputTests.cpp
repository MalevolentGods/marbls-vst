// SPDX-License-Identifier: AGPL-3.0-only
#include "TestHarness.h"
#include "plugin/AutomationTimeline.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include <cmath>
#include <vector>

using namespace marbls;
int main(){
    return test::run("Live Output interpolation matches 128-frame partitions",[]{
        const auto id=static_cast<plugin::ParamId>(plugin::ParameterId::OutputDb);
        auto render=[&](int frames,int offset,bool live,bool startPoint){
            Steinberg::Vst::ParameterChanges changes(1);
            Steinberg::int32 index{};
            auto* queue=changes.addParameterData(id,index);
            if(startPoint)queue->addPoint(0,.8,index);
            queue->addPoint(offset,.6,index);
            plugin::AutomationTimeline timeline;
            timeline.setLiveOutput(live);
            REQUIRE(timeline.admit(&changes,frames));
            auto controls=plugin::defaultParameters();
            timeline.begin(controls,{});
            std::vector<double> result;
            for(int i=0;i<frames;++i){
                timeline.apply(i,controls);
                result.push_back(controls.values[*plugin::parameterIndex(id)]);
            }
            return result;
        };
        auto single=render(256,128,true,false);
        for(int i=0;i<256;++i)REQUIRE(single[i]==(i<128?-12.:-24.));
        REQUIRE(render(128,0,true,false).front()==single[128]);
        const auto half=render(128,64,true,false);
        const auto large=render(256,192,true,false);
        REQUIRE(half.front()<-12.);
        for(int i=0;i<128;++i){
            REQUIRE(large[i]==-12.);
            REQUIRE(large[128+i]==half[i]);
        }
        REQUIRE(render(256,128,false,false)[64]<-12.);
        REQUIRE(render(256,255,true,false)[64]<-12.);
        REQUIRE(std::abs(render(256,128,true,true)[64]+18.)<1e-9);
    });
}
