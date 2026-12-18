// SPDX-License-Identifier: AGPL-3.0-only
#include "WaveformAnalysis.h"
#include <algorithm>
#include <limits>
namespace marbls::sample {
WaveformResult buildWaveform(const DecodedAudio& audio,const ByteSource& source,std::uint64_t limit){
    constexpr std::uint64_t stride=256;
    if(!audio.frames || audio.channels<1 || audio.channels>2)return {{ImportError::Malformed,"Invalid waveform source"},{}};
    auto base=(audio.frames+stride-1)/stride,total=base;
    for(auto size=base;size>1;){size=(size+1)/2;if(size>limit/sizeof(WavePoint) || total>limit/sizeof(WavePoint)-size)return {{ImportError::MemoryLimit,"Waveform hierarchy exceeds its budget"},{}};total+=size;}
    if(total>limit/sizeof(WavePoint))return {{ImportError::MemoryLimit,"Waveform hierarchy exceeds its budget"},{}};
    WaveformResult result;result.points.resize(total);
    std::visit([&](const auto& planes){
        for(std::uint64_t bin=0;bin<base;++bin){
            if(source.cancelled()){result.status={ImportError::Cancelled,"Waveform analysis cancelled"};return;}
            WavePoint p{std::numeric_limits<float>::max(),-std::numeric_limits<float>::max()};
            for(auto frame=bin*stride;frame<std::min((bin+1)*stride,audio.frames);++frame)for(unsigned c=0;c<audio.channels;++c){
                float value;if constexpr(std::is_integral_v<typename std::decay_t<decltype(planes[c])>::value_type>)value=static_cast<float>(planes[c][frame]/2147483648.);else value=planes[c][frame];
                p.minimum=std::min(p.minimum,value);p.maximum=std::max(p.maximum,value);
            }result.points[bin]=p;
        }
    },audio.pcm);
    if(!result.status){result.points.clear();return result;}
    std::uint64_t offset=0,next=base,size=base;
    while(size>1){auto count=(size+1)/2;
        for(std::uint64_t i=0;i<count;++i){if((i&1023)==0 && source.cancelled())return {{ImportError::Cancelled,"Waveform analysis cancelled"},{}};
            auto a=result.points[offset+i*2],b=result.points[offset+std::min(i*2+1,size-1)];result.points[next+i]={std::min(a.minimum,b.minimum),std::max(a.maximum,b.maximum)};
        }offset=next;next+=count;size=count;
    }
    return result;
}
}
