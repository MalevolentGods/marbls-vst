# Playback and VST3 Contract — v1

This contract implements [the specification](../spec.md); user-visible ranges, defaults,
mapping equations and exclusions there are normative. Requirements: FR-001, FR-005–015,
FR-019–022, FR-025; SR-002, SR-004–007, SR-009–010; SC-004–005, SC-007–010.

## Plugin identity and buses

| Field | Fixed v1 value |
|-------|----------------|
| Product | MARBLS |
| Bundle | `com.malevolentgods.marbls` |
| Manufacturer / compatibility code | `Mlvg` / `Mmuc` (not Cobbles' codes) |
| Processor class UID | `DEC67F85C62E4A2AAE8A10AF3EF67D81` |
| Controller class UID | `46F7173909AB4C1093D7474EE29DB2BE` |
| Category | Instrument, Generator |
| Audio | No inputs; one main stereo output; reject alternate arrangements |
| Events | One input; accepted note-ons on any channel; no event output or note-through |
| Sample sizes | VST3 `kSample32` and `kSample64`; identical internal algorithm |
| Supported rates | 44,100; 48,000; 88,200; 96,000; 176,400; 192,000 Hz |
| Frame counts | 0 notifications; 1–65,536 processing frames; no callback-sized allocation |

The MARBLS rename updates the bundle and display names. Keep the processor,
controller, compatibility and parameter IDs fixed for existing validation Sets. Do not set `kDistributable`; controller and processor
share only an explicitly attached per-instance service with lifetime independent of the
view. SDK factory creation, UI connection and teardown perform no file decoding on audio.
The direct adapter, including SDK calls and diagnostics, is inside the real-time audit.

## Stable automation IDs

Use the spec's physical ranges/defaults and normalized conversion; enum values retain
the spec's order. Do not derive IDs from mutable display names or enumeration order.

| Numeric IDs | Parameters in ascending ID order |
|-------------|----------------------------------|
| `0x100`–`0x10F` | rate, clockRange, rhythmModel, rhythmBias, jitter, dejaVu, loopLength, rhythmMemory, xMemory, spread, xBias, steps, xRange, diversity, scale, xClock |
| `0x200`–`0x205` | triggerSource, restartMode, outputDb, fadeInMs, fadeOutMs, bypass |
| `0x300 + laneIndex*0x20 + offset`, offsets `0x00`–`0x0D` | enabled, levelDb, pan, position, positionAmount, transpose, pitchAmount, length, lengthAmount, direction, reverseAmount, polyphony, triggerMode, beatInterval |

Lane index is 0, 1 or 2; these are 64 parameters total. Bypass defaults false and carries
the VST3 bypass flag. Loop Length enum entries are `1,2,3,4,5,6,7,8,10,12,14,16`.
Continuous controls use linear normalized interpolation followed by conversion to the
physical range; generator response curves remain inside the original core. Switches and
enums step at their explicit event offsets. Invalid/non-finite values are rejected with
diagnostics rather than entering DSP. The controller provides begin/perform/end gestures.

Region/slice editing, Import/Cancel/Relink/Collect, portable save/load, audition,
Capture/Reset/New Pattern/Panic are editor commands, not automatable parameters.
The working patch and capture retain these values where applicable without automating
file operations. Reset reports changed parameter values to the controller/host off audio.

Reconstruct each continuous VST3 curve from its ordered points and previous endpoint
(implicit offset -1), including blocks with no new points. No last-point-only collapse.
The test harness re-encodes the same absolute curve into every partition under comparison.
Discrete changes at the same offset apply before musical triggers; safety actions apply
first, then accepted patch commands, automation by numeric ID, MIDI grouping, control
generation and lane events 1/2/3. A safety transition prevents a same-offset trigger from
undoing it. New Pattern/Reset/Capture action order follows coordinator revision order.

## Generator and timing bridge

Reuse the pinned production core's exact five-frame/32 kHz cadence and two-native-frame
gate alignment. Preserve all seven rhythm models and original ratio/range logic. The
host bridge computes PPQ at native tick time, including fractional host-frame position,
using integer tick/sample counters rather than callback-relative counters. Parameter
values presented to a five-frame core call are sampled at its completion boundary;
characterization compares identical native inputs and parameter boundaries.

Host Rhythm lanes use rising `gates[t1/t2/t3]`, never X-dependent `noteGates`.
Beat and Random lanes use the independent scheduler described in the specification. Advance all
t/X/Y state even for disabled lanes, exhausted voices or skipped playback requests.
Hidden defaults: width .5, width variation 0, external sampling false, sample input .5;
Y range 2, division index 4, spread .5, bias .5, steps 0. No entropy writes are added to
the core RandomStream. No global RNG is used for instance musical decisions.

The existing bridge delays each generated frame by
`D = ceil(5 * hostRate / 32000)`: 7/8/14/15/28/30 host samples at the supported rates.
Preserve the internal gate alignment rather than removing it as an apparent delay.
Report D as processing latency; verify with impulse/event probes through the VST3 boundary.
If implementation adds any additional fixed audio delay, it must be included and tested
before qualification. The sinc reader is centered on already-resident sample data and
adds no streaming lookahead delay; the output stage has no lookahead.

### MIDI bridge

In MIDI mode use the original external t clock and external X clock (`clock=2`, `xClock=4`).
Notes 36/38/42 with positive velocity request enabled lanes 1/2/3. Unrelated notes,
disabled-lane notes and velocity-zero note-ons do not clock. Note-offs do not cut one-shots.
At an identical absolute host timestamp, combine accepted lanes into one clock group;
duplicates use the final input-order velocity for that lane. Each accepted distinct group
supplies one pulse to t and X; t output gates never also trigger audio in MIDI mode.

Assign groups in order to
`nativeTick = max(ceil(timestamp * 32000 / hostRate), previousAssignedTick + 1)`.
Only equal original timestamps merge. Distinct groups that fall on the same native tick
remain in a bounded FIFO; do not silently collapse them or add an unapproved lower
trigger-count limit. Adjacent occupied ticks carry explicit `HIGH|RISING` flags; the next
empty tick carries FALLING then LOW. Differential tests feed those same flags to the
unchanged reference core. The original X external-clock stabilization remains intact;
a note can use an unchanged X value during its approximately 2.5 ms startup period.

After the assigned frame's result reaches the output side of the bridge, sample each
requested lane's corresponding X and start the lane event in lane order. Mapping values
are those at actual event start; velocity is the retained request velocity. Native-grid
rounding and queued clocks add deterministic control delay to D. A visible clock-backlog
indicator and maximum-lateness counter expose this delay; fixed host PDC does not compensate
it. With 960 available request slots the additional queued delay is bounded by 30 ms plus
one native tick, and is smaller when slots are used by automation. Queue exhaustion drops
new groups with an overload indication. Tests must prove the precise bound and subsequent
RNG progression. Typical separated notes incur only native-grid rounding and D.

MIDI mode stays usable while transport is stopped. A host stop transition flushes previously
pending groups/releases voices; later note-ons can resume it. Panic, bypass, trigger-source
changes and reinitialization also discard stale pending groups before they can sound.

## Event mapping and DSP

Each event latches sample generation, slice map, X value, source extent, pitch, direction,
velocity and fades. With X range `[low, high]`, `u=clamp((v-low)/(high-low),0,1)`:

- `index=min(N-1,floor(clamp(position+positionAmount*(u-.5),0,1)*N))`.
- `semitones=clamp(transpose+12*v*pitchAmount,-24,24)`; no semitone rounding.
- `fraction=clamp(length*(1-lengthAmount*u),.01,1)`.
- Flip base direction iff `reverseAmount>0 && u>=1-reverseAmount`.

The same v supplies all four choices. No draws, probabilities or Y routing are added.
Slice intervals are half-open source-frame ranges `[a,b)`. Read extent is
`m=max(1,min(b-a,floor((b-a)*fraction)))`. Forward selects `[a,a+m)`; reverse
selects `[b-m,b)`. Calculate the positive playback step and output-frame count once:

```text
step = sourceRate / hostRate * 2^(semitones / 12)
outputFrames = ceil(m / step)
```

Both directions produce exactly `outputFrames` frames unless interrupted by a defined
safety transition. Evaluate the resampler at local source distance `n * step`, using
output indices `0 <= n < outputFrames` and a double-precision distance. For integer
virtual source-frame index k, the forward sequence reads source `a+k` and the reverse
sequence reads source `b-1-k` only when `0 <= k < m`; either sequence returns zero
outside that range. Apply every kernel tap through this virtual sequence, so neither
direction reads neighboring slices. End the event by output-frame count, not by a
reverse interpolation center crossing the first physical source frame. There is no wrap.
Existing events retain their original extent and output-frame count when regions change.

At equal source/host rates, m=100 and -24 semitones give step=0.25 and 400 output frames
in both directions. Tests cover this case, fractional steps, endpoint impulses and short
extents; accumulating a signed physical cursor must not reintroduce direction-dependent
termination.

The normalized windowed-sinc base kernel has 32 taps at rate <=1 and support expanded
by max(1,step), capped at 560 taps. Generate a fixed, interpolated kernel lookup outside
processing; normalize DC response and record its coefficients/version in the DSP manifest.
All loops have explicit support bounds. Validate passband, stopband, duration and impulse
alignment over the full rate/pitch matrix before accepting the implementation.

Envelope endpoints are zero. Use raised-cosine attack/release over the user fades; if
their sum exceeds `outputFrames`, scale both proportionally to fit in output-frame units.
A one-output-frame event produces zero, preserving the boundary guarantee. A one-source-frame
slice can produce several output frames and is not unconditionally silent. Audition and
ordinary events share the fixed 8/lane, 24/instance pool, including all releases.
Each lane admits up to its Polyphony setting (integer 1–8, default 8). Lowering
the limit preserves sounding voices; admission resumes below the new limit. No stealing at capacity:
skip the new audio event, retain the generator's advance and increment overload telemetry.

Lane level, pan and output use five-millisecond sample-counted ramps (current value to
new target); ramps do not restart at callback boundaries. Mono uses equal-power pan
(`theta=(pan+1)*pi/4`); stereo uses a balance control with unity center, attenuating the
opposite channel by a cosine toward either extreme. Stereo channels are never swapped.
Retain native VST3 velocity as normalized [0,1] and use it directly as MIDI gain; only a
MIDI-1 byte fixture/input adapter divides by 127. Host/audition gain is 1. Global -12 dB default
output reduces initial accumulation; the safety saturator remains effective at extremes.

Sum in double, apply output gain, then `y=c*tanh(x/c)` where `c=10^(-1/20)`.
Clamp the converted host value to the largest representable magnitude not above c;
non-finite input/output becomes zero with a latched diagnostic. This is an explicit
saturation policy, not a promise of transparent limiting at high overlap. It adds no
tail. The ceiling is a sample peak, not an intersample true-peak claim.

## Lifecycle and editor behavior

| Event | Required behavior |
|-------|-------------------|
| Initial import | Full region, min(16,frames) equal slices, lane 2 on; no capture; preserve the spec's default controls |
| Successful Replace Sample | Fade old voices <=50 ms, atomically install validated sample, reset region/slices and invalidate capture; preserve performance controls; establish a restart baseline bound to new identity |
| Matching Relink | Restore access without resetting region, controls or capture |
| Region/slice edit | Nonempty bounds, no crossing; future events only; changing region rebuilds equal slices using requested count, capped by region frames |
| Audition | Transport stopped and no MIDI voices; selected slice, forward, lane-2 base pitch/length/level/pan and global fades/output; no RNG or memory advancement |
| Host start/seek/loop | Fade prior voices; Repeatable restores captured/initial engine baseline, retains current controls and primes host phase at destination; Fresh retains evolving engine; no skipped-time replay or forced gate |
| Tempo change | Update PPQ/native bridge; no repitch of existing voices |
| Stop/bypass/Panic | No new events; forced release bounded by min(configured release,50 ms), at least one sample; Panic suspends until next Host start or accepted MIDI note |
| Unbypass/mode switch | Fade/flush, follow Repeatable/Fresh restart, no stale groups |
| Device reinitialization | Clear voices/requests, retain patch; rebuild rate-dependent non-RT preparation and follow restart mode |
| Zero frames/no buffers | Apply bounded parameter/state notifications, publish state; no advancement, audio, division by zero or waits |
| Valid large/variable block | Same absolute timeline; direct output or fixed scratch chunks, no buffer-sized allocation |
| Invalid rate/block >65,536 | Unsupported status, bounded silence of valid supplied output buffers; skip musical work, recover on valid setup |
| Offline/freeze | Same decoder identity, algorithm, clocks and automation as real-time; successful host state restoration completes media preparation before return; never wait on media inside process |

Detect loop wraps within a block from valid host cycle metadata as well as cross-block
position discontinuity. If required transport context is absent/invalid, Host mode produces
bounded silence with a visible status; MIDI mode uses its valid sample clock. Missing media
is silent but retains patch state. Host bypass that stops callbacks cannot be forced to
render a fade; clear stale runtime before subsequent processing and record that host behavior
separately from the plugin bypass test.

With no new triggers, a 300-second slice at -24 semitones lasts at most 1,200 seconds.
Report the finite maximum residual one-shot duration in host samples, conservatively bounded
by `ceil(1200*hostRate)+D`; zero when no source is available. Host-mode stop releases within
50 ms, but the conservative tail also covers MIDI one-shots while transport is stopped.
No free-running Host events begin while the host is flushing a tail.

## UI status and acceptance

Show file name/duration/channels, waveform/region/slices and bounded per-lane playheads;
source reference type; loading/cancel/error/missing-media state; capture pending/available;
voice/event/clock overload; and non-finite/clipping diagnostics. Poll telemetry at 30 Hz,
never invoke UI callbacks from audio. Import jobs survive editor closure. Controls and
cancel acknowledge within 100 ms even if decoder cleanup continues on the worker.

Require exact raw gate/voltage reference results, exact mapped identities/values, event
times within one host sample across block partitions and aligned render differences <=1e-5.
Native host, automation and listening checks remain PENDING until recorded in
validation; passing the headless bridge alone is insufficient.

### Beat/Random delivery

The six new descriptors append after the 58 existing descriptors, retaining every
previous index and numeric ID. Trigger Mode offsets are 0x0C (Rhythm=0, Beat=1,
Random=2); interval offsets are 0x0D (physical beat values .125, .25, .5, 1, 2, 4).
All 64 mask bits are valid, including descriptor 63. Automation ties use numeric IDs.

`BeatScheduler` uses a fixed 32-slot lane-mask ring for the existing maximum 30-sample
latency. It reads host PPQ per sample, updates due positions in beats, and delivers at
most one event per lane/sample. Same-sample mode edits cancel that lane's pending
mask. Rhythm and scheduled masks merge before lane-order mapping. Latest delivered X
is cached with scheduler continuation; no Marbles clock/RNG changes are introduced.

Per-lane Park-Miller streams use multiplier 48271, modulus 2147483647 and nonzero
states. `(state-1)%6` selects a gap; the 2147483646-state period divides evenly by six,
so selection has no modulo imbalance and requires no rejection loop. Seed mixing
uses fixed SplitMix64 constants and the recorded pattern seed plus lane index.
