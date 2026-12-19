// SPDX-License-Identifier: AGPL-3.0-only
#include "TestHarness.h"
#include "RealtimeGuards.h"
#include "dsp/SincReader.h"
#include "dsp/SincTable.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <numbers>
#include <thread>
#include <type_traits>
using namespace marbls;
constexpr unsigned sources[]{1,7350,8000,11025,12000,16000,22050,24000,32000,44100,47999,48000,64000,88200,96000,176400,192000};
constexpr unsigned hosts[]{44100,48000,88200,96000,176400,192000};
constexpr double pitches[]{-24,-12,0,7.37,12,24};
sample::SampleAsset asset(unsigned rate,sample::Pcm pcm,unsigned channels=2){
    state::SampleIdentity id;id.rate=rate;id.layout=channels==1?state::Layout::Mono:state::Layout::LeftRight;id.frames=std::visit([](auto& p){return p[0].size();},pcm);
    return {id,{},std::move(pcm)};
}
sample::SampleAsset signal(unsigned rate,unsigned frames,double frequency){
    sample::FloatPlanes pcm;for(auto& p:pcm)p.resize(frames);
    for(unsigned i=0;i<frames;++i){auto angle=2*std::numbers::pi*frequency*i;pcm[0][i]=std::cos(angle);pcm[1][i]=std::sin(angle);}
    return asset(rate,std::move(pcm));
}
// Scalar reference for the original binary64 evaluation order, including clipped taps.
template<class Planes>
std::array<double,2> reference(const Planes& pcm,unsigned channels,unsigned begin,unsigned end,
                               bool reverse,double step,unsigned n){
    using namespace dsp::kernel;
    const auto scale=std::max(1.,step),position=n*step;
    const int first=int(std::ceil(position-radius*scale));
    std::array<double,2> result{};
    double total=0;
    for(int i=first;i<first+int(std::ceil(32*scale));++i){
        const double x=std::abs((position-i)/scale)*resolution;
        if(x>=radius*resolution)continue;
        auto k=unsigned(x);
        const double w=coefficients[k]+(x-k)*(coefficients[k+1]-coefficients[k]);
        total+=w;
        if(i<0 || unsigned(i)>=end-begin)continue;
        for(unsigned c=0;c<channels;++c)result[c]+=w*pcm[c][reverse?end-1-i:begin+i];
    }
    const double gain=1/total/(std::is_same_v<Planes,sample::IntegerPlanes>?2147483648.:1.);
    return {result[0]*gain,result[1]*gain};
}
int main(){int failures=0;double worstPass=0,worstAlias=0,worstDc=0;std::uint64_t spectralPoints=0;unsigned worstTaps=0;
    failures+=test::run("192 kHz dense pitch sweeps retain exact scalar tap order",[]{
        auto compare=[]<class Planes>(Planes pcm,unsigned channels){
            unsigned seed=71;
            for(unsigned c=0;c<channels;++c){
                pcm[c].resize(4096);
                for(auto& value:pcm[c]){
                    seed=seed*1664525u+1013904223u;
                    if constexpr(std::is_same_v<Planes,sample::IntegerPlanes>)value=std::int32_t(seed);
                    else value=float(std::int32_t(seed)/2147483648.);
                }
            }
            auto data=asset(192000,pcm,channels);
            dsp::SincReader reader;
            for(bool reverse:{false,true})for(auto host:{44100u,48000u,192000u})
            for(double pitch:{-24.,-12.,-9.6,0.,2.4875,7.37,12.,24.}){
                REQUIRE(reader.prepare(data,13,4087,reverse,host,pitch));
                const auto length=unsigned(reader.span().outputFrames);
                for(unsigned i=0;i<64;++i)for(auto n:{i,length-1-i,(i*7919)%length}){
                    auto expected=reference(pcm,channels,13,4087,reverse,reader.span().step,n);
                    REQUIRE(reader.read(n)==expected);
                    const auto group=reader.readFour(n);
                    REQUIRE(group[0]==expected);
                    for(unsigned j=1;j<4;++j)REQUIRE(group[j]==reader.read(n+j));
                }
            }
        };
        for(auto channels:{1u,2u}){
            compare(sample::IntegerPlanes{},channels);
            compare(sample::FloatPlanes{},channels);
        }
    });
    failures+=test::run("fractional groups match every phase row, midpoint and scaled tail exactly",[]{
        // 511/2048 visits all 1024 rows and their midpoints, including the
        // integer center. Non-dyadic steps exercise both sides of row edges.
        auto check=[]<class Planes>(Planes pcm,unsigned channels){
            for(unsigned c=0;c<channels;++c){
                for(int i=0;i<4096;++i){
                    const int value=(i*7919+c*71)%12347-6173;
                    if constexpr(std::is_same_v<Planes,sample::IntegerPlanes>)pcm[c].push_back(value);
                    else pcm[c].push_back(float(value)/6173);
                }
            }
            for(unsigned rate:{375u*511,24000u,47999u,48000u,48001u,96000u,49501u,51001u,52501u,53999u,192000u}){
                const bool sweep=rate==375*511;
                auto data=asset(rate,pcm,channels);
                for(bool reverse:{false,true}){
                    dsp::SincReader reader;
                    REQUIRE(reader.prepare(data,11,4089,reverse,sweep?192000:48000,
                                           sweep?-24.:rate==192000?23.99:0.));
                    const auto span=reader.span();
                    if(sweep)REQUIRE(span.step==511./2048);
                    for(unsigned i=0;i<(sweep?2048u:128u);i+=4){
                        for(auto n:{64+i,unsigned(span.outputFrames)-1-i}){
                            const auto group=reader.readFour(n);
                            for(unsigned j=0;j<4;++j){
                                const auto expected=n+j<span.outputFrames
                                    ?reference(pcm,channels,11,4089,reverse,span.step,n+j)
                                    :std::array<double,2>{};
                                REQUIRE(group[j]==expected);
                            }
                        }
                    }
                }
            }
        };
        for(unsigned channels:{1u,2u}){
            check(sample::IntegerPlanes{},channels);
            check(sample::FloatPlanes{},channels);
        }
    });
    failures+=test::run("expanded pitch ramps retain exact taps around group and power-of-two boundaries",[]{
        sample::IntegerPlanes pcm;
        for(unsigned c=0;c<2;++c)
            for(int i=0;i<16384;++i)pcm[c].push_back((i*7919+int(c)*71)%12347-6173);
        const auto data=asset(48000,pcm);
        for(bool reverse:{false,true})for(int i=0;i<128;++i){
            const double seconds=i/16.;
            for(double pitch:{12.-24.*seconds/60.,12.*seconds/60.}){
                dsp::SincReader reader;
                REQUIRE(reader.prepare(data,5,16381,reverse,48000,pitch));
                const auto step=reader.span().step;
                for(unsigned center=32;center<=8192;center*=2){
                    const auto n=unsigned(center/step)-2;
                    const auto group=reader.readFour(n);
                    for(unsigned j=0;j<4;++j)
                        REQUIRE(group[j]==reference(pcm,2,5,16381,reverse,step,n+j));
                }
            }
        }
    });
    failures+=test::run("sparse four-frame windows preserve every isolated tap in either channel",[]{
        auto check=[]<class Planes>(Planes planes,unsigned channels){
            using Value=typename Planes::value_type::value_type;
            for(unsigned c=0;c<channels;++c)planes[c].resize(1024);
            for(bool reverse:{false,true})for(double pitch:{-24.,-9.6,7.37,24.}){
                constexpr unsigned n=20;
                const auto step=4*std::exp2(pitch/12);
                const auto first=int(std::ceil(n*step-16*step));
                const auto limit=int(std::ceil((n+3)*step-16*step)+std::ceil(32*step));
                for(unsigned c=0;c<channels;++c)for(int k=first-1;k<=limit;++k){
                    const unsigned at=reverse?1010-k:13+k;
                    planes[c][at]=std::is_integral_v<Value>?Value(1):std::numeric_limits<Value>::min();
                    auto data=asset(192000,planes,channels);
                    dsp::SincReader reader;
                    REQUIRE(reader.prepare(data,13,1011,reverse,48000,pitch));
                    const auto group=reader.readFour(n);
                    for(unsigned j=0;j<4;++j)REQUIRE(group[j]==reader.read(n+j));
                    planes[c][at]=0;
                }
            }
        };
        for(auto channels:{1u,2u}){
            check(sample::IntegerPlanes{},channels);
            check(sample::FloatPlanes{},channels);
        }
    });
    failures+=test::run("every whole step matches the scalar kernel including non-power-of-two ratios",[]{
        sample::FloatPlanes pcm;
        for(unsigned c=0;c<2;++c)for(unsigned i=0;i<2048;++i)
            pcm[c].push_back(float(int((i*193+c*71)%101)-50)/50);
        for(unsigned step=1;step<=17;++step){
            const unsigned host=step==17?44100:48000;
            auto data=asset(step*host/4,pcm);
            for(bool reverse:{false,true}){
                dsp::SincReader reader;
                REQUIRE(reader.prepare(data,0,2048,reverse,host,24));
                REQUIRE(reader.span().step==step);
                for(unsigned n:{15,16,17,48,80}){
                    auto group=reader.readFour(n);
                    for(unsigned j=0;j<4;++j)
                        REQUIRE(group[j]==reference(pcm,2,0,2048,reverse,step,n+j));
                }
                REQUIRE(reader.readFour(UINT64_MAX)==dsp::SincReader::Frames{});
            }
        }
    });
    for(auto source:sources)for(auto host:hosts)for(auto pitch:pitches){
        auto label=std::to_string(source)+"/"+std::to_string(host)+"/"+std::to_string(pitch);
        failures+=test::run("rate geometry "+label,[&]{
            auto data=signal(source,100,0);const auto step=double(source)/host*std::exp2(pitch/12);
            const auto count=std::uint64_t(std::ceil(100/step));
            for(bool reverse:{false,true}){
                dsp::SincReader reader;test::resetGuards();bool prepared;
                {test::RealtimeScope rt;prepared=reader.prepare(data,0,100,reverse,host,pitch);}
                REQUIRE(prepared && test::guardCounts().clean());auto span=reader.span();
                REQUIRE(span.step==step && span.outputFrames==count);
                REQUIRE(count>=100/step && count-100/step<1);
                REQUIRE(span.taps>=32 && span.taps<=560);worstTaps=std::max(worstTaps,span.taps);
                REQUIRE(reader.read(count)==std::array<double,2>{});
                REQUIRE(reader.read(UINT64_MAX)==std::array<double,2>{});
            }
        });
        failures+=test::run("response sweep "+label,[&]{
            const auto step=double(source)/host*std::exp2(pitch/12);const auto scale=std::max(1.,step);
            auto measure=[&](double frequency){
                auto data=signal(source,2048,frequency);dsp::SincReader reader;REQUIRE(reader.prepare(data,0,2048,false,host,pitch));
                const auto first=std::uint64_t(std::ceil((16*scale+2)/step));
                const auto last=std::uint64_t(std::floor((2046-16*scale)/step));REQUIRE(last>first+32);
                double minimum=2,maximum=0;test::resetGuards();
                {test::RealtimeScope rt;for(unsigned k=0;k<32;++k){
                    auto n=first+(std::uint64_t(k)*7919)%(last-first);
                    auto y=reader.readFour(n)[0];
                    REQUIRE(y==reader.read(n));
                    auto magnitude=std::hypot(y[0],y[1]);minimum=std::min(minimum,magnitude);maximum=std::max(maximum,magnitude);
                }}
                REQUIRE(test::guardCounts().clean());spectralPoints+=32;return std::array{minimum,maximum};
            };
            for(unsigned f=0;f<=16;++f){auto bounds=measure(.025*f/scale);
                REQUIRE(std::isfinite(bounds[0]) && bounds[0]>0 && std::isfinite(bounds[1]));
                const auto error=std::max(std::abs(20*std::log10(bounds[0])),std::abs(20*std::log10(bounds[1])));worstPass=std::max(worstPass,error);
                REQUIRE(error<=.1);
                if(!f){auto dc=std::max(std::abs(bounds[0]-1),std::abs(bounds[1]-1));worstDc=std::max(worstDc,dc);REQUIRE(dc<=1e-5);}
            }
            if(.6/step<=.5)for(unsigned f=0;f<=16;++f){auto bounds=measure(.6/step+(.5-.6/step)*f/16);
                worstAlias=std::max(worstAlias,bounds[1]);REQUIRE(bounds[1]<=.001);
            }
        });
    }
    failures+=test::run("seeded legal integer rates preserve both directional counts",[]{
        unsigned random=7281;
        for(unsigned i=0;i<1024;++i){random=random*1664525u+1013904223u;auto source=1+random%192000;
            random=random*1664525u+1013904223u;auto extent=1+random%1000;
            auto host=hosts[i%6];double pitch=-24+48*double(random%10001)/10000;
            auto data=signal(source,extent,0);dsp::SincReader a,b;
            REQUIRE(a.prepare(data,0,extent,false,host,pitch) && b.prepare(data,0,extent,true,host,pitch));
            auto expected=std::ceil(extent/(double(source)/host*std::exp2(pitch/12)));
            REQUIRE(a.span().outputFrames==expected && b.span().outputFrames==expected);
            REQUIRE(a.span().taps<=560 && b.span().taps<=560);
        }
    });
    failures+=test::run("400-frame regression and reversed virtual samples",[]{
        sample::FloatPlanes pcm;pcm[0].resize(116,std::numeric_limits<float>::quiet_NaN());pcm[1]=pcm[0];
        sample::FloatPlanes reversed;for(auto& p:reversed)p.resize(100);
        for(unsigned i=0;i<100;++i)for(unsigned c=0;c<2;++c){pcm[c][8+i]=float((i*17+c*3)%37)/37;reversed[c][99-i]=pcm[c][8+i];}
        auto data=asset(48000,std::move(pcm));auto reversedData=asset(48000,std::move(reversed));
        for(double pitch:{-24.,-7.37,0.,12.,24.}){
            dsp::SincReader reverse,reference;REQUIRE(reverse.prepare(data,8,108,true,48000,pitch));REQUIRE(reference.prepare(reversedData,0,100,false,48000,pitch));
            REQUIRE(reverse.span().outputFrames==reference.span().outputFrames);
            if(pitch==-24)REQUIRE(reverse.span().outputFrames==400);
            for(std::uint64_t n=0;n<reverse.span().outputFrames;++n){auto a=reverse.read(n),b=reference.read(n);REQUIRE(a==b);REQUIRE(std::isfinite(a[0]) && std::isfinite(a[1]));}
        }
    });
    failures+=test::run("every tap zero-extends the selected extent in either direction",[]{
        for(unsigned extent:{1,2,3,4,5,7,8,9,17,100})for(bool reverse:{false,true})for(double pitch:{-24.,-3.33,0.,24.}){
            sample::FloatPlanes clean,poisoned;for(unsigned c=0;c<2;++c){clean[c].resize(extent);poisoned[c].resize(extent+32,std::numeric_limits<float>::quiet_NaN());
                for(unsigned i=0;i<extent;++i)poisoned[c][16+i]=clean[c][i]=i==0?1.f:i==extent-1?-.5f:0.f;}
            auto a=asset(44100,std::move(clean)),b=asset(44100,std::move(poisoned));dsp::SincReader x,y;
            REQUIRE(x.prepare(a,0,extent,reverse,48000,pitch));REQUIRE(y.prepare(b,16,16+extent,reverse,48000,pitch));
            for(std::uint64_t n=0;n<x.span().outputFrames;++n){
                auto left=x.read(n),right=y.read(n);
                REQUIRE(left==right && std::isfinite(left[0]));
                auto group=y.readFour(n);
                for(unsigned j=0;j<4;++j)REQUIRE(group[j]==x.read(n+j));
            }
        }
    });
    failures+=test::run("integer precision, endpoint impulses and zero latency",[]{
        for(unsigned at:{0,8,31})for(bool reverse:{false,true}){
            sample::IntegerPlanes pcm;pcm[0].resize(32);pcm[0][at]=1073741825;
            auto data=asset(48000,std::move(pcm),1);dsp::SincReader reader;REQUIRE(reader.prepare(data,0,32,reverse,48000,0));
            unsigned peak=0;double high=0;
            for(unsigned n=0;n<32;++n){auto y=reader.read(n);if(std::abs(y[0])>high){high=std::abs(y[0]);peak=n;}REQUIRE(y[1]==0);}
            REQUIRE(peak==(reverse?31-at:at));REQUIRE(std::abs(high-1073741825/2147483648.)<=1e-12);
        }
        auto data=signal(48000,1,0);dsp::SincReader shortReader;
        REQUIRE(shortReader.prepare(data,0,1,false,48000,-24));REQUIRE(shortReader.span().outputFrames==4);
        REQUIRE(shortReader.read(0)[0]>.99 && shortReader.read(1)[0]>0);
    });
    failures+=test::run("fractional impulse interpolation is centered with no direction-dependent tail",[]{
        sample::FloatPlanes pcm;pcm[0].resize(64);pcm[0][16]=1;
        auto data=asset(48000,std::move(pcm),1);
        for(bool reverse:{false,true}){dsp::SincReader reader;REQUIRE(reader.prepare(data,0,64,reverse,48000,-12));
            auto peak=2*(reverse?63-16:16);REQUIRE(reader.span().outputFrames==128);
            REQUIRE(std::abs(reader.read(peak)[0]-1)<1e-12);
            for(unsigned offset=1;offset<16;++offset)REQUIRE(std::abs(reader.read(peak-offset)[0]-reader.read(peak+offset)[0])<1e-12);
        }
    });
    failures+=test::run("concurrent readers share immutable tables and assets without shared cursors",[]{
        auto data=signal(192000,2048,.03);std::array<double,2> expected{},actual{};
        auto render=[&](unsigned direction){dsp::SincReader reader;bool prepared;double sum=0;
            {test::RealtimeScope rt;prepared=reader.prepare(data,0,2048,direction,44100,7.37);
             for(std::uint64_t n=0;n<reader.span().outputFrames;n+=4)
                 for(auto y:reader.readFour(n))sum+=y[0]+y[1];}
            return prepared?sum:std::numeric_limits<double>::quiet_NaN();};
        expected={render(0),render(1)};test::resetGuards();
        std::thread first([&]{actual[0]=render(0);}),second([&]{actual[1]=render(1);});first.join();second.join();
        REQUIRE(actual==expected && test::guardCounts().clean());
    });
    failures+=test::run("reject invalid ranges rates pitch and retain bounded silence",[]{
        auto data=signal(48000,32,0);dsp::SincReader reader;
        REQUIRE(!reader.prepare(data,3,3,false,48000,0));REQUIRE(!reader.prepare(data,9,8,false,48000,0));
        REQUIRE(!reader.prepare(data,0,33,false,48000,0));REQUIRE(!reader.prepare(data,0,32,false,0,0));
        REQUIRE(!reader.prepare(data,0,32,false,12345,0));REQUIRE(!reader.prepare(data,0,32,false,48000,24.01));
        REQUIRE(!reader.prepare(data,0,32,false,48000,std::numeric_limits<double>::quiet_NaN()));
        REQUIRE(reader.span().outputFrames==0 && reader.read(0)==std::array<double,2>{});
    });
    std::cout<<std::setprecision(12)<<"RESPONSE points="<<spectralPoints<<" max_taps="<<worstTaps<<" dc_error="<<worstDc<<" passband_db="<<worstPass<<" alias_amplitude="<<worstAlias<<'\n';
    return failures?1:0;
}
