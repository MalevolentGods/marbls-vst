# Compressed import adapters

T029 implements the compressed routes behind `sample::decodeAudio`. All work is
worker-side; these APIs are not called from process/setProcessing. T021's 121
compressed fixture rows pass in Debug, Release and ASan/UBSan, alongside the
380 PCM/FLAC rows and identity tests. This is component evidence. ImportService,
resource accounting, native Live comparisons, timing and listening remain open.

## Vorbis

The byte preflight validates complete page extents, CRC, stream serial/sequence,
continuation flags, required Vorbis identification attributes, matching chained
formats, complete EOS and final granules. Reads are at most one 65,307-byte Ogg
page. Decode opens each sequential link separately with pinned libvorbis 1.3.7,
without building a whole-file chain index. Packet holes, read failures and final
frame-count disagreements fail the whole result. Opus and Ogg FLAC are excluded.
The worker allocation ledger now covers libvorbis setup/codebook storage; see
[import transaction accounting](IMPORT_SERVICE.md). Native process-memory
qualification remains separate from codec allocation tests.

The short fixtures put all audio packets in one EOS page. FFmpeg 9.1 returns
padded samples beyond that page's final granule, and its whole-chain result also
contains boundary samples. `tests/fixtures/vorbis_oracle.py` independently decodes
each logical stream with native FFmpeg and retains exactly [0, EOS granule).
This follows the [Xiph granule convention](https://www.xiph.org/vorbis/doc/Vorbis_I_spec.html).
It never reads plugin output or searches for alignment. Raw whole-file output,
per-link hashes/ranges, prior manifest rows and failure logs remain recorded in
T029. The retained streams compare at normalized RMS below 1.8e-7.

## Apple routes

MPEG-1/2 Layer III preflight checks complete frames, consistent attributes, ID3/
APE extents and present Xing frame counts. It accepts tagged CBR/VBR, untagged
streams, misleading extensions and MPEG in RIFF/WAVE. ADTS validation checks
complete frame extents, rate/channel interpretation and consistent headers.
Neither format is required to invent an EOS marker. The fixture matrix exercises
AAC-LC; it does not establish other AAC profile support or free-format MPEG.

MP4's structural scan uses checked 64-bit atom extents, skips mdat/free/video
payloads, rejects external data references, and requires one permitted audio
track. AVFoundation separately preflights tracks and protection using a local
file URL. Its asynchronous result has owned lifetime and bounded/cancellable
worker waiting. AudioToolbox receives only the held byte source via callbacks;
reads are broken into <=64 KiB chunks. AVFoundation does not decode video. The
production ImportService must verify pathname/descriptor stability before and
after this metadata preflight; the fixture descriptor is not that transaction.

AudioConverter reads bounded packet batches and emits source-rate PCM in chunks
of at most 4,096 frames. ALAC explicitly requests signed packed int32; lossy
formats request float32. Cookie storage is capped at 64 KiB. Raw output is counted
through clean EOF, only the validated playable range is stored, and incomplete
ranges/read/decode failures return no asset. ALAC's last packet may contain fewer
samples than its nominal packet size; actual raw count and actual discarded tail
are retained. Tests preserve exact 16/20/24/32-bit ALAC values.

Gapless trim is applied by this adapter once, using packet-table or Xing/LAME
metadata. The raw AudioConverter route avoids ExtAudioFile's automatic trimming.
Apple MP3 decoding intrinsically removes 529 decoder-delay frames and fills an
identical zero tail when returning a full untagged stream. The MPEG encoder delay
therefore applies directly to Apple's decoded coordinates; FFmpeg's native
coordinates include the additional 529. Tagged fixture comparisons have zero
additional alignment. For the two untagged fixtures, the test manifest explicitly
sets a fixed reference lead of 529, checks identical full frame counts, compares
the corresponding interval and asserts every trailing Apple sample is zero.
No waveform-dependent search or optional-metadata rejection is used. Runtime
identity retains all AudioConverter frames when gapless metadata is absent.

The Apple codec services are unavailable inside this environment's sandbox
(`fmt?`); native component tests run outside it with read-only generated inputs.
Tests do not emit sound or install a plugin. Source/OS identity is required in
provenance because system codecs can change across macOS releases.

## Independent ALAC fixture correction

Cross-decoding exposed an ALAC Rice-history defect shared by the original FFmpeg
encoder and decoder. Their round trip passed but Apple differed on two stereo
24-bit signals. The published [FFmpeg patch by metebalci](https://mail-archive.com/ffmpeg-devel%40ffmpeg.org/msg191797.html)
uses the coded residual for the history-clamp decision. The local development
patch preserves that fix and its attribution; FFmpeg remains absent from runtime.
Only the 44.1/48 kHz stereo 24-bit encoded streams changed. Corrected native FFmpeg
oracles still equal their known source PCM exactly, and Apple now equals those
oracles exactly. Cross-decoding old/new incompatible inputs fails as expected.
Old files, binary, hashes and red logs are retained, rather than relaxing integer
tolerance. See T029's correction records and `tests/fixtures/toolchain.json`.
