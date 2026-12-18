# Strict PCM and native FLAC decoding

The byte-source interface borrows a worker-owned read-only descriptor. Every read
is bounded by its validated extent; codecs cannot request bytes outside it. The
later ImportService is responsible for descriptor/path stability, complete-file
hashing, reservations, latest-request ownership and publication. Decoder results
are staging values, not live SampleAsset generations.

`CodecProbe` examines bytes rather than extensions. RIFF/WAVE and FORM/AIFF/AIFF-C
checks include container/chunk bounds, duplicate required chunks, PCM attributes,
frame alignment/counts, AIFF-C compression/version, integral source rate, channel
layout and the 2 GiB/300-second/playable-memory limits. WAV supports integer
8/16/24/32 and float32, including the PCM/float extensible subtypes. AIFF supports
signed integer 8/16/24, NONE/twos, 16-bit sowt, and big-endian fl32. Aliases use the
same content path. Unrecognized compressed PCM has an explicit unsupported error.

JUCE 9.0.6 reads a synthesized small PCM header plus a bounded view of the original
payload. Original metadata is validated/skipped by the probe, not copied into
JUCE metadata maps. The view reads at most 64 KiB at once; the decode loop handles
4096 frames at a time, directly into source-rate int32 or float32 planes. Short
source reads are latched independently of JUCE's return value, so its zero-padding
behavior cannot turn that failure into a published success. Float sanitation is
shared with MediaIdentity. No temporary audio file or resampling is performed.

Native FLAC uses the pinned libFLAC 1.5.0 C API directly. The adapter checks
STREAMINFO, frame attributes and sequence, error callbacks/CRC, decoded count,
clean end and consumed position, plus MD5 when supplied. Optional all-zero MD5
and optional zero total-sample count are accepted. Without a count, a bounded
block-only first pass determines the exact allocation before the second decode.
At most front L/R planes are retained for 3–8-channel FLAC, with a warning;
libFLAC's multichannel block scratch never becomes a full multichannel asset.

T020/T028 cover 230 PCM/AIFF and 150 FLAC manifest rows: 346 accepted files with
independent decoded oracles and 34 contract rejections. All integer comparisons
are exact; float comparison tolerance is 1e-6 after specified sanitization. These
suites and the seven identity tests pass in Debug, Release and ASan+UBSan. Source
and fixture manifests still verify. Four large PCM resource cases remain assigned
to T023/T036; no throughput or full memory-budget claim follows from this gate.

Ogg Vorbis and Apple MP3/AAC/ALAC paths are not implemented by T028. Full import
transactions, current-patch preservation, actual Live format acceptance, listening
and product performance remain separate pending tasks.
