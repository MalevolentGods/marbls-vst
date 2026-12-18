// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "sample/SampleAsset.h"
namespace marbls::dsp {
struct Playhead {
    sample::Generation generation;
    double sourceFrame{};
    unsigned lane{};
};
}
