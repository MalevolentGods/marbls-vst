# Source-rate interpolation

A voice prepares one `SincReader` over an immutable sample and its half-open event
extent. Both directions have exactly `ceil(extent / step)` frames, where
`step = sourceRate / hostRate * exp2(semitones / 12)`. Output n addresses the virtual
source at `n * step`; reverse maps virtual k to `end - 1 - k`. Every tap outside the
extent returns zero without touching a neighboring slice. No accumulated reverse
cursor determines event duration, and a one-source-frame extent can span multiple
output frames. Envelopes are a separate voice-stage responsibility.

The fixed continuous kernel is a sinc with a radius-16 Kaiser window, beta 8.6.
It has 32 base taps and scales its support by max(1, step); the maximum supported
ratio needs 558 taps, below the 560-tap ceiling. A 16,385-entry binary64 table uses
linear interpolation at 1/1024-frame spacing. Per-output normalization includes
the full kernel, even where the virtual sample is zero, so it preserves interior
DC without changing the specified boundary extension. The table occupies 131,080
bytes and is conservatively attributed to each instance's runtime/table budget.

`scripts/generate-sinc-table.py` deterministically generates the header and
`docs/dsp-manifest.json`; `--check` verifies both. CMake configuration runs this
check. The manifest records generator, test contract, header and binary64-value
hashes. Negative controls modify only an owned temporary copy and demonstrate
that stale and missing tables fail verification.

T024 recorded the independent expected signals and thresholds before coefficient
selection. T032 evaluates 612 named source/host/pitch combinations, 1,024 seeded
integer-rate geometries and 403,648 interior response points. Complex unit tones
avoid FFT leakage: cosine and sine planes measure phase-independent magnitude.
The fixed tests sweep through 80% of the lower Nyquist and from 120% of destination
Nyquist through source Nyquist wherever that stopband exists. They also cover
poisoned neighbors, forward/reverse virtual equivalence, exact low-bit integer
precision, endpoint/fractional impulses, short extents and simultaneous readers.

Debug, Release, ASan+UBSan and TSan pass. The observed worst passband error is
0.0006955 dB, alias amplitude 0.00005263 (about -85.6 dBFS), and DC error 1.11e-16.
The limits remain 0.1 dB, -60 dBFS and 1e-5 respectively. Actual prepare/read calls
are wrapped in realtime guards; there are no processing allocations, locks or
mutable global cursors. These are component correctness results, not native
callback-performance or listening qualification. Voice envelopes, mixing and
actual SDK playback remain subsequent tasks.

## Apple Silicon grouped reads

The voice pool retains four dry stereo frames per voice (1,536 bytes for
24 voices). Every fourth local output frame, the reader evaluates the next
four positions from their absolute indices. Only immutable source reads are
grouped. Envelopes, gain and pan smoothing, release, mixing, termination and
playhead reporting still advance one sample at a time. A new voice starts
at index zero. Exact-identity relinking preserves already read samples.

The first and last windows bound the entire group because the step is
positive. The reader clips their combined support to the slice, then
checks the actual PCM bits in each active channel. For at least four
source frames, a nonzero first vector ends the check immediately. Otherwise
a bounded NEON reduction checks the remaining words. The final four-word
load may overlap the previous one and always ends within the slice.
If every word is zero, all four dry frames are zero. A negative floating
zero takes the ordinary path. No amplitude threshold, waveform estimate,
lookahead into adjacent slices or persistent cache is involved.

For shorter spans or any nonzero window crossing the event extent, the
original scalar read handles the group, including silence past the output
count. The voice pool still advances all ramps and release counters.
The raised-cosine envelope returns one directly where both fades have
completed their rise to unity. T094 measurements
separate silence, dense PCM and native replacement timing.

- Whole steps from 1 through 17 reuse 4,896 compile-time binary64 weights
  (39,168 bytes plus row metadata within the existing runtime allowance).
  Their DC sums use the original tap order. Each frame accumulates stereo
  samples with NEON and shares the same coefficients with the other frames.
- At fractional steps, each NEON lane follows a separate output frame.
  Four consecutive samples from each window are interleaved before widening.
  Each output still accumulates its own normalization and PCM in tap order.
- Below step 1, the 16 distances on either side of the center share a
  fractional part. A compile-time transpose of the kernel puts those 16
  samples next to each other for each phase. Interpolation between adjacent
  rows retains the exact subphase. An integer center uses row 1024 on the
  descending side and row 0 on the ascending side.
- Above step 1, each four-tap group starts from the original window
  distance minus its integer offset. Four groups can overlap their
  independent divisions and table loads. Each 16-byte entry holds the
  base and the original binary64 forward difference. Rounding the positive
  table coordinate down gives the same integer part as truncation while
  the index conversion runs independently. The last zero to three taps
  use scalar lookup. Neither direction loads extra PCM. The power-of-two
  resolution still scales the divisor without approximating its reciprocal.

The Release reader stores 17,409 segments including zero padding. They
occupy 278,544 bytes, replacing 17,410 single doubles (139,280 bytes).
The phase rows remain 1,025 × 16 doubles. All tables are immutable.
No per-voice storage or callback setup is added. The
expanded-window measurements
cover early pitch ramps and exact agreement with the original reader.
The fractional reader measurements
separate the reader benchmark from complete SDK calls.

Regression and performance evidence includes
zero-tolerance comparisons and the scope of the short native retest.

## Overlapping stereo windows on arm64

The four-frame reader shares converted stereo samples for steps 0.5, 1
and 2 when all four windows are inside the slice. At half speed an even
output index starts on an integer source frame. The windows then start
at offsets 0, 1, 1 and 2 relative to the first window. Each alternate
window uses a fixed half-phase kernel with its own DC sum. Odd starting
indices retain the general fractional path. At unity and double speed
the offsets are 0, 1, 2, 3 and 0, 2, 4, 6 respectively. Every accumulator
receives taps in the original order. Neither the kernel table nor the
comparison tolerance changes.

## First playback

After validating the host configuration, VST3 `setupProcessing` exercises
both clipped and interior reads on a private, nonzero 128-frame stereo
integer asset. The scratch source and reader use 48 kHz at −12, 0 and
+12 semitones, forward and reversed. Each pair of `readFour` calls starts
at output indices 0 and 40. Even the widest interior group fits within the
sample. The test reader requires exactly six preparations and twelve reads.
Setup discards the result and releases the scratch storage before returning.
No sample is published, no voice or generator advances, and neither
`setProcessing` nor `process` performs the warm-up. This moves first-use
work into setup without guaranteeing subsequent page residency.
See the paired SDK and Live starts.
