// SPDX-License-Identifier: AGPL-3.0-only
#include "TestHarness.h"
#include <juce_audio_formats/juce_audio_formats.h>
int main() {
    return marbls::test::run("codec linkage only", [] {
        juce::WavAudioFormat wav;
        juce::AiffAudioFormat aiff;
        juce::FlacAudioFormat flac;
        juce::OggVorbisAudioFormat vorbis;
        REQUIRE(wav.canDoStereo() && aiff.canDoStereo() && flac.canDoStereo() && vorbis.canDoStereo());
    });
}
