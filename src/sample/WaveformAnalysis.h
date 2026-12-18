// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Codecs.h"
namespace marbls::sample {
struct WaveformResult {ImportStatus status;std::vector<WavePoint> points;};
WaveformResult buildWaveform(const DecodedAudio&,const ByteSource&,std::uint64_t maximumBytes);
}
