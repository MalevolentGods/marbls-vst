# Third-party notices

MARBLS uses the AGPL-3.0-only route selected in the implementation plan.
The complete project license text is [LICENSE](../LICENSE). This inventory records
source inputs; final corresponding-source packaging is still unqualified.

| Input | License / retained notice |
|---|---|
| Cobbles contributors, 2026 | AGPL-3.0-only; [license](cobbles/LICENSE), [inherited modifications](cobbles/THIRD_PARTY_NOTICES.md) |
| Marbles, Emilie Gillet | MIT notice in each [production source](../third_party/cobbles/third_party/marbles/random/t_generator.h) and pristine counterpart |
| stmlib, Emilie Gillet | MIT; [license](reference/stmlib/LICENSE); third-party hardware notices retained in the source tree, unused by the desktop engine |
| JUCE 9.0.6, JUCE contributors | Selected AGPL route; [license](JUCE/LICENSE.md), [complete SPDX inventory](JUCE/JUCE.spdx.json) |
| Steinberg VST3 SDK and included submodules | MIT; [SDK license](vst3sdk/LICENSE.txt), individual notices retained in each source subtree |
| libFLAC 1.5.0 | BSD-3-Clause, included in JUCE; [notice](<../third_party/JUCE/modules/juce_audio_formats/codecs/flac/Flac Licence.txt>) |
| libogg 1.3.6 | BSD-3-Clause; [notice](../third_party/JUCE/modules/juce_audio_formats/codecs/ogg/COPYING) |
| libvorbis 1.3.7 | BSD-3-Clause; [notice](../third_party/JUCE/modules/juce_audio_formats/codecs/vorbis/COPYING) |

JUCE contains additional dependencies with their original notices and SPDX
inventory retained. This software is based in part on the work of the Independent
JPEG Group. The source manifest includes unused upstream tools/examples and
their licenses; their presence does not mean they are linked into the plugin.
Apple frameworks are supplied by the selected SDK/OS and are not redistributed.
Trademarks remain the property of their respective owners.

No commercial JUCE license or relicensing of Cobbles is claimed. Source/fixture
rights, exact linked components and final source packaging must be reviewed again
against the actual candidate before any distribution.

## Local staging scope

The source archive retains the complete pinned trees, including JUCE example
assets under their upstream notices. The instrument uses the Apple system
decoders for MP3, AAC and ALAC. FFmpeg is an independent fixture tool only.
The [fixture recipes](../tests/fixtures/README.md) and local FFmpeg patches
are included without the tool binaries, generated audio or listening material.
The four original MARBLS factory demos are synthesized from the included
recipe during the build. They use no third-party recordings. No redistribution
rights are assumed for external recordings. The exact component revisions,
paths and file hashes are in the [source inventory](../docs/source-manifest.json).
