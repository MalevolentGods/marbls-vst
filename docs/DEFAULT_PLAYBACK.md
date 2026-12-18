# Default playback component

The initial mapping enables lane 2 only and reads its corresponding X2 value.
With the default bipolar range and position/amount controls it selects
`min(N-1, floor(clamp((X2+5)/10, 0, 1)*N))`. Import establishes the full source
region with min(16, frames) equal slices. Mapping copies event bounds, generation,
X, velocity and default fades without drawing randomness. T044 extends the helper
to the [full pure mapping](LANE_MAPPING.md) while preserving these defaults.

The voice pool contains exactly 24 fixed slots, eight per lane. Playing and
releasing voices occupy the same slots. Full lanes drop new events, increment a
saturating overload counter and leave generator state untouched. A voice borrows
its immutable generation through the source-rate reader; its owner must keep
that generation alive until `references(generation)` becomes false. No callback
owns a shared pointer or frees sample storage.

Events use the reader's fixed `ceil(extent/step)` frame count in both directions.
Raised-cosine attack/release lengths are scaled together when they exceed the
output span. Both endpoints are zero; one output frame is silent, while a single
source frame converted into several outputs can produce nonzero middle frames.
Safety releases use the configured fade-out capped at 50 ms or the remaining event span.
Mono is centered with equal-power gain; stereo channel order and center gain
are preserved. Editable lane level/pan and sample-counted smoothing are described in [edited playback](EDITED_PLAYBACK.md).

The pool sums in double. The default output gain is -12 dB, followed by
`c*tanh(x/c)` with `c=10^(-1/20)`. Float conversion clamps to the largest float not
above c. Nonfinite values become zero and latch a diagnostic. This is a sample
peak ceiling; it is neither transparent limiting nor an intersample peak claim.

T025 retains 13 intended missing-behavior failures and separate characterization
of existing defaults. T033 passes seven affected executables in Debug, Release,
ASan+UBSan and TSan. The default constant boundary's measured largest jump is
0.00295477 at 48 kHz, below 0.01. Large finite samples with 24 overlapping voices
remain bounded. Corresponding-X selection, exact voice durations, capacity
including releases, generator progression, short events and block-partition
invariance pass through the headless clock/pool/output composition.

These T033 results do not establish actual VST3 output, native callback performance,
UI workflows or listening. Subsequent T026/T034 evidence covers the SDK adapter; later stories
complete editable controls, capture and host lifecycle behavior.
