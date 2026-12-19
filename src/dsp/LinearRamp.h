// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
namespace marbls::dsp {
// Fixed sample-count interpolation. Repeated targets never restart a ramp.
struct LinearRamp {
    double current{},target{},origin{};
    unsigned frame{},frames{};
    void reset(double value) noexcept {current=target=origin=value;frame=frames=0;}
    void set(double value,unsigned length) noexcept {
        if(value==target)return;
        if(!length){reset(value);return;}
        origin=current;target=value;frame=0;frames=length;
    }
    void advance(unsigned count) noexcept {
        if(frame>=frames || !count)return;
        frame=count>=frames-frame?frames:frame+count;
        current=frame==frames?target:origin+(target-origin)*(double(frame)/frames);
    }
    double next() noexcept {advance(1);return current;}
};
}
