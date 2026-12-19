// SPDX-License-Identifier: AGPL-3.0-only
#include "SincReader.h"
#include "SincTable.h"
#include <algorithm>
#include <cmath>
#if defined(__aarch64__) && !defined(MARBLS_SCALAR_SINC)
#define MARBLS_NEON 1
#include <arm_neon.h>
#endif
#include <utility>
#include <type_traits>
namespace marbls::dsp {
namespace {
constexpr unsigned maxTaps=560;
// A rounded-up window may include less than one frame beyond support.
// Zero segments cover this tail, including the endpoint. Store a base
// and its binary64 forward difference in one aligned NEON load.
static_assert(kernel::coefficients.back()==0);
alignas(16) constexpr auto segments=[]{
    std::array<std::array<double,2>,kernel::coefficients.size()+kernel::resolution> result{};
    for(unsigned i=0;i+1<kernel::coefficients.size();++i)
        result[i]={kernel::coefficients[i],kernel::coefficients[i+1]-kernel::coefficients[i]};
    return result;
}();

constexpr double coefficient(double distance) noexcept {
    const auto x=(distance<0?-distance:distance)*kernel::resolution;
    if(x>=kernel::radius*kernel::resolution)return 0;
    const auto index=static_cast<unsigned>(x);const auto fraction=x-index;
    return segments[index][0]+fraction*segments[index][1];
}
template<class T>
constexpr double divisor=std::is_same_v<T,std::int32_t>?2147483648.:1.;

#if MARBLS_NEON
// Whole source steps repeat exactly the same kernel at every output frame.
// Build the rows once at compile time, with the same left-to-right DC sum.
template<unsigned Step>
struct FixedKernel {
    std::array<double,2*kernel::radius*Step> weights{};
    double total{};
    constexpr explicit FixedKernel(double phase=0) {
        for(int i=0;i<int(weights.size());++i){
            weights[i]=coefficient((double(int(kernel::radius*Step)-i)-phase)/Step);
            total+=weights[i];
        }
    }
};
template<unsigned Step> constexpr FixedKernel<Step> fixed{};

struct Row {const double* weights;double total;};
template<std::size_t... I>
constexpr auto makeRows(std::index_sequence<I...>) {
    return std::array{Row{fixed<I+1>.weights.data(),fixed<I+1>.total}...};
}
constexpr auto rows=makeRows(std::make_index_sequence<maxTaps/(2*kernel::radius)>{});

template<class T>
float64x2_t pair(const T* data) noexcept {
    if constexpr(std::is_same_v<T,float>)return vcvt_f64_f32(vld1_f32(data));
    else return vcvtq_f64_s64(vmovl_s32(vld1_s32(data)));
}

// Moving the power-of-two resolution into the divisor preserves rounding.
float64x2_t coefficientsAt(float64x2_t distance,double scale) noexcept {
    const auto x=vabsq_f64(distance)/vdupq_n_f64(scale/kernel::resolution);
    const auto k=vcvtq_u64_f64(x);
    const auto fraction=x-vrndmq_f64(x);
    const auto a=vld1q_f64(segments[k[0]].data());
    const auto b=vld1q_f64(segments[k[1]].data());
    const auto base=vzip1q_f64(a,b);
    return base+fraction*vzip2q_f64(a,b);
}

// Form two stereo frames from adjacent taps. Keep the accumulation in
// virtual source order, including when reading backwards.
template<bool Reverse,bool Stereo,class T>
void addPair(float64x2_t& sum,const T* left,const T* right,int tap,float64x2_t weights) noexcept {
    const int index=Reverse?-tap-1:tap;
    const auto l=pair(left+index);
    const auto r=Stereo?pair(right+index):float64x2_t{};
    const auto low=vzip1q_f64(l,r),high=vzip2q_f64(l,r);
    sum+=vmulq_laneq_f64(Reverse?high:low,weights,0);
    sum+=vmulq_laneq_f64(Reverse?low:high,weights,1);
}

// Check the actual PCM bits, never a rounded waveform or a level threshold.
// A negative float zero conservatively falls through to the normal filter.
// The caller guarantees at least four samples. Overlap the last vector so
// the check never reads past the window, even at a slice boundary.
template<class T>
bool allZero(const T* data,unsigned count) noexcept {
    auto bits=[](const T* p){
        if constexpr(std::is_same_v<T,float>)return vreinterpretq_u32_f32(vld1q_f32(p));
        else return vreinterpretq_u32_s32(vld1q_s32(p));
    };
    if(vmaxvq_u32(bits(data)))return false;
    uint32x4_t combined=bits(data+count-4);
    for(unsigned i=4;i<count-4;i+=4)combined|=bits(data+i);
    return !vmaxvq_u32(combined);
}

// At octave ratios adjacent stereo windows overlap at predictable
// offsets. Slide widened frames through four independent sums, preserving
// tap order. The half-step specialization starts on an integer position.
constexpr FixedKernel<1> halfPhase{.5};
enum class Speed {Half,Unity,Double};

template<Speed speed,bool Reverse,class T>
SincReader::Frames octaveStereo(const T* left,const T* right) noexcept {
    constexpr int sign=Reverse?-1:1;
    auto sample=[&](int i){
        if constexpr(std::is_same_v<T,float>)
            return vcvt_f64_f32(float32x2_t{left[sign*i],right[sign*i]});
        else
            return vcvtq_f64_s64(vmovl_s32(int32x2_t{left[sign*i],right[sign*i]}));
    };
    constexpr auto& row=fixed<speed==Speed::Double?2:1>;
    float64x2_t sums[4]{};
    if constexpr(speed==Speed::Double){
        auto a=sample(0),b=sample(1),c=sample(2),d=sample(3),e=sample(4),f=sample(5);
        #pragma clang loop unroll_count(2)
        for(int tap=0;tap<int(row.weights.size());tap+=2){
            const auto g=sample(tap+6),h=sample(tap+7);
            const auto x=vdupq_n_f64(row.weights[tap]),y=vdupq_n_f64(row.weights[tap+1]);
            sums[0]+=a*x;sums[1]+=c*x;sums[2]+=e*x;sums[3]+=g*x;
            sums[0]+=b*y;sums[1]+=d*y;sums[2]+=f*y;sums[3]+=h*y;
            a=c;b=d;c=e;d=f;e=g;f=h;
        }
    }else{
        auto a=sample(0),b=sample(1),c=sample(2);
        #pragma clang loop unroll_count(4)
        for(int tap=0;tap<int(row.weights.size());++tap){
            const auto w=vdupq_n_f64(row.weights[tap]);
            if constexpr(speed==Speed::Unity){
                const auto d=sample(tap+3);
                sums[0]+=a*w;sums[1]+=b*w;sums[2]+=c*w;sums[3]+=d*w;
                a=b;b=c;c=d;
            }else{
                // ceil(position - radius) advances by 0,1,1,2.
                const auto v=vdupq_n_f64(halfPhase.weights[tap]);
                sums[0]+=a*w;sums[1]+=b*v;sums[2]+=b*w;sums[3]+=c*v;
                a=b;b=c;
                if(tap+1<int(row.weights.size()))c=sample(tap+3);
            }
        }
    }
    SincReader::Frames frames;
    for(int i=0;i<4;++i){
        const double total=speed==Speed::Half && i%2?halfPhase.total:row.total;
        vst1q_f64(frames[i].data(),sums[i]*(1/total/divisor<T>));
    }
    return frames;
}

// Four independent output frames share the same weights at whole steps.
// The caller guarantees all four windows are inside the selected slice.
template<bool Reverse,bool Stereo,class T>
SincReader::Frames wholeSteps(const T* left,const T* right,int step,int taps) noexcept {
    const auto row=rows[step-1];
    float64x2_t sums[4]{};
    for(int tap=0;tap<taps;tap+=2){
        const auto weights=vld1q_f64(row.weights+tap);
        #pragma clang loop unroll(full)
        for(int i=0;i<4;++i)
            addPair<Reverse,Stereo>(sums[i],left,right,tap+i*step,weights);
    }
    SincReader::Frames frames;
    const double gain=1/row.total/divisor<T>;
    for(int i=0;i<4;++i)vst1q_f64(frames[i].data(),sums[i]*gain);
    return frames;
}

// With unit kernel scale, distances on each side of the center differ by
// integers. Store the original table by phase so those taps are contiguous.
using PhaseRow=std::array<double,kernel::radius>;
constexpr auto phases=[]{
    std::array<PhaseRow,kernel::resolution+1> result{};
    for(unsigned phase=0;phase<result.size();++phase)
        for(unsigned i=0;i<kernel::radius;++i)
            result[phase][i]=kernel::coefficients[i*kernel::resolution+phase];
    return result;
}();
static_assert(kernel::radius%4==0);
struct Phase {
    const double* a;
    const double* b;
    double fraction;
    explicit Phase(double x) noexcept {
        const auto k=unsigned(x);
        a=phases[k].data();
        b=phases[std::min(k+1,kernel::resolution)].data();
        fraction=x-k;
    }
    float64x2_t pair(int i) const noexcept {
        const auto base=vld1q_f64(a+i);
        return base+vdupq_n_f64(fraction)*(vld1q_f64(b+i)-base);
    }
};

// A fractional step gives each output a different phase. Each SIMD lane
// follows one output frame so every addition stays in scalar tap order.
// Boundary windows use read() instead and never fetch a neighboring slice.
template<bool Reverse,bool Stereo,class T>
void twoFrames(const T* left,const T* right,double position,double next,int first,int second,
               ReadSpan plan,std::array<double,2>* dest) noexcept {
    const int diff=Reverse?first-second:second-first;
    constexpr int sign=Reverse?-1:1;
    float64x2_t sumL{},sumR{},total{};
    // For interior windows first and second are nonnegative integers.
    // Subtracting them from the larger positions is exact in binary64.
    const float64x2_t start={position-first,next-second};
    auto load=[&](const T* data){
        if constexpr(std::is_same_v<T,float>)return vld1q_f32(data);
        else return vld1q_s32(data);
    };
    auto accumulate=[&](int tap,float64x2_t w0,float64x2_t w1,float64x2_t w2,float64x2_t w3){
        total+=w0;total+=w1;total+=w2;total+=w3;
        auto visit=[&](const T* data,float64x2_t& value){
            const auto a=load(data+sign*tap-3*Reverse);
            const auto b=load(data+sign*tap-3*Reverse+diff);
            auto low=[&](auto x){
                if constexpr(std::is_same_v<T,float>)return vcvt_f64_f32(vget_low_f32(x));
                else return vcvtq_f64_s64(vmovl_s32(vget_low_s32(x)));
            };
            auto high=[&](auto x){
                if constexpr(std::is_same_v<T,float>)return vcvt_high_f64_f32(x);
                else return vcvtq_f64_s64(vmovl_high_s32(x));
            };
            // Interleave the same tap from both windows before widening.
            auto x=__builtin_shufflevector(a,b,0,4,1,5);
            auto y=__builtin_shufflevector(a,b,2,6,3,7);
            value+=w0*(Reverse?high(y):low(x));
            value+=w1*(Reverse?low(y):high(x));
            value+=w2*(Reverse?high(x):low(y));
            value+=w3*(Reverse?low(x):high(y));
        };
        visit(left,sumL);
        if constexpr(Stereo)visit(right,sumR);
    };
    if(plan.step<1){
        // Each half has a common fractional part. At an integer position
        // the descending half uses the last row, the ascending half row 0.
        const auto phase=(start-vdupq_n_f64(kernel::radius-1))*kernel::resolution;
        auto half=[&]<bool Descending>(float64x2_t x){
            Phase a(x[0]),b(x[1]);
            #pragma clang loop unroll(full)
            for(int j=0;j<int(kernel::radius);j+=4){
                const int i=Descending?int(kernel::radius)-4-j:j;
                const auto p=a.pair(i),q=b.pair(i),r=a.pair(i+2),t=b.pair(i+2);
                if constexpr(Descending)
                    accumulate(j,vzip2q_f64(r,t),vzip1q_f64(r,t),vzip2q_f64(p,q),vzip1q_f64(p,q));
                else
                    accumulate(j+kernel::radius,vzip1q_f64(p,q),vzip2q_f64(p,q),vzip1q_f64(r,t),vzip2q_f64(r,t));
            }
        };
        half.template operator()<true>(phase);
        half.template operator()<false>(vdupq_n_f64(kernel::resolution)-phase);
    }else{
        const double scale=plan.step;
        const int taps=int(plan.taps);
        // The starting distance is at most the position. Subtracting
        // whole taps stays exact until the magnitude crosses the next
        // power of two above that position. The support extends less
        // than two frames beyond it, so at most one rounding can occur.
        // Independent groups let the CPU overlap table loads and divides.
        int tap=0;
        #pragma clang loop unroll_count(4)
        for(;tap+3<taps;tap+=4){
            const auto distance=start-vdupq_n_f64(tap);
            const auto w0=coefficientsAt(distance,scale);
            const auto w1=coefficientsAt(distance-vdupq_n_f64(1),scale);
            const auto w2=coefficientsAt(distance-vdupq_n_f64(2),scale);
            const auto w3=coefficientsAt(distance-vdupq_n_f64(3),scale);
            accumulate(tap,w0,w1,w2,w3);
        }
        for(;tap<taps;++tap){
            const float64x2_t w={coefficient((position-(first+tap))/scale),coefficient((next-(second+tap))/scale)};
            total+=w;
            sumL+=w*float64x2_t{double(left[sign*tap]),double(left[sign*tap+diff])};
            if constexpr(Stereo)sumR+=w*float64x2_t{double(right[sign*tap]),double(right[sign*tap+diff])};
        }
    }
    const auto gain=vdupq_n_f64(1)/total/divisor<T>;
    sumL*=gain;sumR*=gain;
    dest[0]={sumL[0],sumR[0]};
    dest[1]={sumL[1],sumR[1]};
}
#endif
}
bool SincReader::prepare(const sample::SampleAsset& asset,std::uint64_t first,std::uint64_t last,
                         bool backward,unsigned hostRate,double semitones) noexcept {
    plan={};channels={};channelCount=0;
    if(hostRate!=44100 && hostRate!=48000 && hostRate!=88200 && hostRate!=96000 && hostRate!=176400 && hostRate!=192000)return false;
    const auto& id=asset.identity;auto count=static_cast<unsigned>(id.layout);
    if(!id.rate || id.rate>192000 || count<1 || count>2 || first>=last || last>id.frames ||
       id.frames>512ull*1024*1024/(count*4) || !std::isfinite(semitones) || semitones<-24 || semitones>24)return false;
    bool shape=std::visit([&](const auto& pcm){
        for(unsigned c=0;c<count;++c){if(pcm[c].size()!=id.frames)return false;channels[c]=pcm[c].data();}return true;
    },asset.pcm);
    if(!shape)return false;
    const double step=double(id.rate)/hostRate*std::exp2(semitones/12);
    const auto frames=std::ceil(double(last-first)/step);const auto taps=static_cast<unsigned>(std::ceil(2*kernel::radius*std::max(1.,step)));
    if(!std::isfinite(frames) || frames<1 || frames>=9007199254740992. || taps>maxTaps)return false;
    plan={step,static_cast<std::uint64_t>(frames),taps};begin=first;end=last;reverse=backward;channelCount=count;
    integer=std::holds_alternative<sample::IntegerPlanes>(asset.pcm);return true;
}
SincReader::Frames SincReader::readFour(std::uint64_t n) const noexcept {
    if(n>=plan.outputFrames)return {};
    #if MARBLS_NEON
    const double radius=kernel::radius*std::max(1.,plan.step);
    // SampleAsset bounds the physical frame count to at most 2^27.
    const int first=int(std::ceil(n*plan.step-radius));
    const int last=int(std::ceil((n+3)*plan.step-radius));
    // The four overlapping windows form one contiguous span. Clip it to
    // the event before mapping to physical addresses in either direction.
    const int limit=last+int(plan.taps);
    const int lo=std::max(0,first),hi=std::min(int(end-begin),limit);
    if(hi-lo>=4){
        const auto offset=reverse?end-hi:begin+lo;
        auto silent=[&]<class T>(){
            return allZero(static_cast<const T*>(channels[0])+offset,hi-lo) &&
                   (channelCount==1 || allZero(static_cast<const T*>(channels[1])+offset,hi-lo));
        };
        if(integer?silent.template operator()<std::int32_t>():silent.template operator()<float>())return {};
    }
    if(first==lo && limit==hi){
        auto render=[&]<class T,bool Reverse,bool Stereo>() noexcept {
            const auto* left=static_cast<const T*>(channels[0]);
            const auto* right=static_cast<const T*>(channels[1]);
            auto start=[&](int index){return Reverse?end-1-index:begin+index;};
            if constexpr(Stereo)if(plan.step==.5 && n%2==0)
                return octaveStereo<Speed::Half,Reverse>(left+start(first),right+start(first));
            const auto step=unsigned(plan.step);
            if(step && step<=rows.size() && step==plan.step){
                const auto offset=start(first);
                if constexpr(Stereo){
                    if(step==1)return octaveStereo<Speed::Unity,Reverse>(left+offset,right+offset);
                    if(step==2)return octaveStereo<Speed::Double,Reverse>(left+offset,right+offset);
                }
                return wholeSteps<Reverse,Stereo>(left+offset,Stereo?right+offset:nullptr,step,plan.taps);
            }
            Frames frames;
            for(int i:{0,2}){
                const double x=(n+i)*plan.step,y=(n+i+1)*plan.step;
                const int a=int(std::ceil(x-radius)),b=int(std::ceil(y-radius));
                const auto offset=start(a);
                twoFrames<Reverse,Stereo>(left+offset,Stereo?right+offset:nullptr,x,y,a,b,plan,&frames[i]);
            }
            return frames;
        };
        auto typed=[&]<class T>(){
            if(channelCount==1){
                if(reverse)return render.template operator()<T,true,false>();
                return render.template operator()<T,false,false>();
            }
            if(reverse)return render.template operator()<T,true,true>();
            return render.template operator()<T,false,true>();
        };
        return integer?typed.template operator()<std::int32_t>():typed.template operator()<float>();
    }
    #endif
    return {read(n),read(n+1),read(n+2),read(n+3)};
}
std::array<double,2> SincReader::read(std::uint64_t outputIndex) const noexcept {
    if(outputIndex>=plan.outputFrames)return {};
    const auto position=double(outputIndex)*plan.step,scale=std::max(1.,plan.step);
    const auto first=static_cast<std::int64_t>(std::ceil(position-kernel::radius*scale));
    const auto extent=end-begin;
    auto render=[&]<class T>() noexcept {
        const auto* left=static_cast<const T*>(channels[0]);const auto* right=static_cast<const T*>(channels[1]);
        std::array<double,2> result{};double normalization=0;
        for(unsigned tap=0;tap<plan.taps;++tap){
            const auto index=first+tap;const auto weight=coefficient((position-double(index))/scale);normalization+=weight;
            // Normalize the complete kernel, but never dereference out-of-extent taps.
            if(index<0 || static_cast<std::uint64_t>(index)>=extent)continue;
            const auto physical=reverse?end-1-index:begin+index;
            result[0]+=weight*double(left[physical]);
            if(channelCount==2)result[1]+=weight*double(right[physical]);
        }
        const auto gain=1/normalization/divisor<T>;
        result[0]*=gain;result[1]*=gain;return result;
    };
    return integer?render.template operator()<std::int32_t>():render.template operator()<float>();
}
}
