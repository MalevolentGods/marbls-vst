# Qualification fixtures

These are test inputs, not plugin import/support results. `manifest.json` records
each generated file's attributes, complete SHA-256, logical byte length, independent
decoded reference and fixed trim convention. Binary media and raw decoded oracles
stay in ignored `generated/` storage. Source code, recipes, hashes and permission
records are retained. Do not add generated music to a source package.

## Toolchain and independent references

`toolchain.json` records the signed FFmpeg 9.1 source archive, signature, official
key fingerprint, compiler configuration, encoder dependencies and binary hashes.
The official signing key was checked against
[FFmpeg release verification](https://ffmpeg.org/download.html#release-verification).
The original signature remains valid for the original archive. Builds use the
pinned Command Line Tools explicitly through `DEVELOPER_DIR`.

FFmpeg native PCM/FLAC/Vorbis/MP3/AAC/ALAC decoders produce the reference float64
streams. AudioToolbox is disabled in that build. Installed FLAC 1.5.0, LAME 3.100
and Vorbis 1.3.7 are used only for **encoding** test inputs, with binary hashes
recorded. Apple `afconvert` encodes 20/32-bit ALAC; decoding still uses FFmpeg.
Codec service access may require running that encoder outside the sandbox.

The signed upstream FFmpeg decoder rejects an uncompressed 32-bit stereo ALAC
frame because it checks a 33-bit *prediction* width before reading the raw-frame
flag. `patches/ffmpeg-9.1-alac-raw32.patch` scopes that check to compressed frames.
The test tool is therefore **FFmpeg 9.1 plus the recorded local patches**, not an unmodified
upstream binary. The archive, patch, original binary and rebuilt binary identities
are retained separately. The original failure is in
alac-oracle-red.log.
`verify_oracles.py` checks exact source PCM, unchanged existing decode hashes,
the original failure, and retention of the compressed 33-bit rejection guard.
These patches are not linked into the plugin or shipped as its decoder.

T029 additionally applies `patches/ffmpeg-9.1-alac-rice-history.patch`, based on
[metebalci’s published FFmpeg patch](https://mail-archive.com/ffmpeg-devel%40ffmpeg.org/msg191797.html).
The old encoder and decoder shared an incompatible Rice-history clamp, so their
round trip concealed errors in two stereo 24-bit fixtures. Both corrected streams
now match known source PCM in independent FFmpeg and Apple decoding. Old streams
and the pre-fix binary remain diagnostic inputs; cross-decoding negative controls
reproduce the mismatch. T029 records the exact corrections.

Vorbis oracles now decode each logical stream independently and apply its declared
EOS granule, retaining the original untrimmed FFmpeg outputs. Untagged MP3 checks
use the explicitly recorded Apple 529-frame decoder convention and verify its
zero tail. Neither correction uses signal-dependent alignment. See
[compressed import details](../../docs/COMPRESSED_IMPORT.md).

Reproduction, from repository root with the recorded tools available:

```sh
python3 tests/fixtures/generate.py --large
python3 tests/fixtures/edge_cases.py
python3 tests/fixtures/apple_encodings.py
python3 scripts/verify-pins.py --routine
```

The optional decoder diagnostics in `verify_oracles.py` also require the
unpatched and pre-Rice-fix FFmpeg binaries. The `regression/` directory
holds four frozen malformed or randomized inputs, two older ALAC controls,
sanitized state chunks, compressed test payloads, a stripped routing model
and the 3,000 audible frames of a synthetic stereo render. These exercise
tooling without a saved Live project. Keep local listening records ignored.
See [local qualification storage](../../docs/DEVELOPMENT.md#local-qualification-storage)
for the optional private fixture and full verification.

Generation fails on encoder/decoder errors. The `--limit` option is only a local
development probe and never establishes full coverage. The accepted manifest is
reviewed separately; generating files cannot silently replace accepted hashes.
All output paths are task-owned. `--large` creates sparse MP4 free-box padding to
exactly 2,147,483,648 and 2,147,483,649 logical bytes, with/without video. Complete
hashing covers the sparse bytes. The resource fixtures also include 300-second
48/192 kHz stereo PCM and one-source-frame-over variants. Large float64 oracles
consume several GiB; this is test storage, not plugin memory usage.

## Matrix and malformed cases

PCM covers signed/unsigned depths, integer extrema and low bits, channel-marked
values, float32, silence, impulses, constants, one-frame audio, odd chunks and
non-finite/extreme floats. AIFF-C covers NONE/twos, **16-bit sowt**, and fl32.
Apple defines sowt as 16-bit little-endian in
[Sound sample descriptions](https://developer.apple.com/documentation/quicktime-file-format/sound_sample_descriptions.md).
The exploratory 8/24-bit sowt headers conflict with that codec and are retained
as negative fixtures; they must not be counted as accepted endian combinations.
NONE/twos AIFF-C and AIFF cover the required 8/16/24-bit big-endian PCM.

FLAC covers 8/16/24-bit and 1–8 channels; runtime tests must select only front L/R
and show the required notice for multichannel sources. Compressed fixtures cover
Vorbis, MPEG-1/2 CBR/VBR, misleading WAV aliases, RIFF MP3, AAC-LC M4A/ADTS and
16/20/24/32-bit ALAC. Short ADTS explicitly selects FFmpeg's AAC demuxer because
auto-detection can reject a valid stream with very few frames.

The manifest separates format-invalid combinations from encoder coverage. MPEG
rate constraints and ADTS's lack of a 192 kHz sampling-frequency index are explicit;
no impossible MPEG-1/2 96/192 kHz fixtures are manufactured. M4A AAC currently uses
the native AAC-LC encoder's rates through 96 kHz; this does not independently prove
all possible AAC profiles or explicit-frequency configurations unsupported.
Native Live acceptance remains a later gate.

Negative fixtures include length overflow, EOF truncation, CRC/MD5/count corruption,
invalid Ogg granules/chains, excluded codecs/channels, multiple/no audio tracks,
synthetic protection, source-byte and duration overflow. Missing optional FLAC
MD5/count and MP3 gapless metadata remain valid. A negative fixture is rejected
according to the contract even if FFmpeg is permissive; decoder leniency is not
the import acceptance oracle. Service recipes specify owned-copy mutation,
cancellation at each preparation stage, allocation failures and synthetic memory
boundaries for T020–T023.

## Musical material and permission

The optional 30-second recording is reserved for authorized local tests.
Keep the originals read-only and store permission records and copies outside Git.
Never include personal recordings in a distribution. Listening requires a named
listener and separate results for each material type and candidate. The synthetic
technical signals are project-authored under AGPL-3.0-only.
