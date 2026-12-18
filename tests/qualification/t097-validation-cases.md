# T097 validation cases: final integrated listening

Use a fresh copy for each candidate. Record results in local evidence.

This checklist expands [T097's listening procedure](final-listening.md) and the
prepared worksheet.
The governing acceptance criteria are [SC-004 and SC-008](../../specs/001-generative-sample-manipulation/spec.md).
The case IDs match worksheet rows L01–L12. Each subcase below needs an observation;
a pass for one subcase must not silently stand in for the others.

## Before starting

- [ ] Confirm T090 and T091 acceptance and limitations for the candidate under test.
- [ ] The final candidate is identified by executable SHA-256 and source identity,
  and the binary actually loaded by Live is verified. See the
  cleanup evidence. Confirm the loaded module
  anew for listening and keep historical diagnostic sessions separate.
- [ ] Record listener name, date, Live/macOS versions, audio device/driver, sample
  rate, buffer size, clock source, and monitoring path (headphones/speakers/interface).
  Record unknown details as unknown, not guessed.
- [ ] Use an isolated saved Set and a comfortable listening level. Preserve originals.
- [ ] Verify source hashes using the authorized material manifest (local only):
  drum `listening-drums-crisp.wav`, vocal `listening-vocals-membrane.mp3`, and field
  `listening-field-wetloop4.wav`, under `tests/fixtures/generated/`.
  These recordings are authorized for local qualification, not redistribution.
- [ ] Copy the blank worksheet to a fresh directory under `evidence/listening/final/`.

The prepared worksheet has 36 rows: the 12 cases for each of the three recordings.
This is a conservative execution plan, not an added requirement to test every
possible setting combination. SC-004 specifically requires all three recordings.
For shared behavior checks, identify exactly which recordings/settings were observed;
any shared coverage needs an explicit rationale, not an automatic copied pass.

**Work at your own pace.** An operator or harness may prepare settings, playback,
recordings and comparisons. No resource-capture window or synchronized clicking is
required. Stop between cases and repeat anything unclear. SC-004 still has its
five-minute editing criterion: record elapsed time after the exercise, without a
countdown or a requirement to rush. A longer or unmeasured trial is recorded honestly.
Keep [T094 resource measurements](native-resource-response.md) separate from listening.

## L01 — Transport, Panic and bypass

**Actions**

- [ ] Start and stop ordinary Host-trigger playback.
- [ ] Press Panic while voices are sounding, then restart transport.
- [ ] Exercise plugin bypass and the documented host bypass path while sounding;
  restore playback afterward. Record which bypass control was used.

**Listen for:** unintended clicks, abrupt level jumps, stuck sound, or stale events
returning on restart. Distinguish real transients in the source from new defects.

**Pass evidence:** each transition sounds clean, sound releases as expected, and
restart resumes the intended patch. Note host bypass that suppresses callbacks
separately. A human report does not measure the 50 ms shutdown limit; link applicable
native/automated timing evidence rather than claiming it by ear.

## L02 — Region, slices, boundaries and direction

**Actions**

- [ ] Select a nonempty region, change slice count, and move an interior boundary.
- [ ] Play short and long slices in forward and reverse directions.
- [ ] Audition a selected slice while stopped; compare with its source material.
- [ ] Disable Arrangement Loop when judging a full slice whose duration exceeds
  the loop, so host wrap releases are not mistaken for slice truncation.

**Listen for:** wrong material, unexpected truncation, clicks at boundaries, or
channel-order changes. Audition is forward and uses lane 2 base controls.

**Pass evidence:** audible selection/direction agrees with the configured geometry,
with clean boundaries at default fades. Record region, slice count/boundaries,
direction and source identity. Exact bounds require companion automated evidence.

## L03 — Repitch, fades and dense output

**Actions**

- [ ] Compare zero transpose with both extremes (−24 and +24 semitones) and at least
  one fractional setting; record the exact value used.
- [ ] Compare default fades with shorter and longer fade settings, on short and
  long material. Record all fade values.
- [ ] Increase overlapping activity at a safe monitoring level, then reduce
  lane/output gain to distinguish intentional saturation from unintended artifacts.
- [ ] Change level and pan during playback and listen to their transitions.

**Listen for:** wrong pitch/speed/duration relationships, rough transitions,
unintended clicks or abrupt level changes. Repitch changes speed and duration
together; it is not time stretching. Dense overlap can intentionally saturate.

**Pass evidence:** expected musical behavior and no unintended transition artifacts.
SC-008 additionally requires controlled constant-level boundary evidence at 48 kHz:
with default fades, no boundary-induced adjacent-sample jump exceeds **0.01 full
scale**. Link the applicable measured result. Musical listening alone cannot certify
that numerical threshold; intentionally reduced fades are recorded separately.

## L04 — Edits and source replacement during playback

**Actions**

- [ ] Change region/slices, position, length, transpose and direction during playback.
- [ ] Replace the recording with another authorized source while playing.
- [ ] Listen before, during and after replacement; inspect the new Ready state.

**Listen for:** unintended clicks, unexplained dropout, old/new source confusion or
stale captured material. Existing slices retain their event geometry; later triggers
use accepted edits. Successful replacement resets region/slices/capture while
preserving performance controls.

**Pass evidence:** audible behavior matches these transitions and the resulting
patch is usable. Record both sources and settings. This is an ordinary musical
replacement test: no simultaneous portable-save operation or timed capture is needed.

## L05 — MIDI velocity and dense clocks

**Actions**

- [ ] Select MIDI trigger source. Trigger enabled lanes with notes 36, 38 and 42,
  using different velocities, while the host is stopped and playing.
- [ ] Play simultaneous lane notes and a prepared dense note sequence.
- [ ] Observe Clock/Drops feedback; use Panic and then a new accepted note.

**Listen for:** lane correspondence, appropriate velocity response, stuck audio,
spurious extra triggers, and recovery after dense input. Note-offs do not shorten
one-shots; dense distinct note times can queue at the generator clock resolution.

**Pass evidence:** heard behavior agrees with the documented MIDI/queue rules.
Record the MIDI sequence, trigger source, velocities and diagnostics. Exact event
ordering, queue bounds and timing need harness evidence, not listening inference.

## L06 — Three-lane correspondence and trigger modes

**Actions**

- [ ] Enable and listen to each lane separately, then combine them.
- [ ] Change each lane's level/pan and its position, pitch, length and reverse X
  amounts separately; record settings and audible changes.
- [ ] Exercise Host Rhythm, Beat and Random modes, including distinct lane settings.

**Listen for:** the intended lane responding, unintended coupling, wrong stereo
placement, or a lane behaving as though another lane's controls were selected.
Rhythm follows generator gates; Beat uses its interval; Random chooses new gaps.

**Pass evidence:** three independently controlled lanes behave as documented.
X1/X2/X3 correspondence and absence of Y substitution require matching reference or
mapping tests; listening supplements those checks rather than proving exact routing.

## L07 — Polyphony and skipped triggers

**Actions**

- [ ] Use a repeatable dense pattern with long enough slices to reach capacity.
- [ ] Compare low and high lane limits, including 1 and 8 voices.
- [ ] Lower a limit while voices sound, then restore it.

**Listen for:** voices being cut off unexpectedly, abrupt level jumps or unstable
behavior at capacity. Existing voices should finish; new triggers are skipped while
at capacity, including after a limit is lowered.

**Pass evidence:** clean, expected voice behavior, with settings and observed counts
recorded. Link a deterministic harness comparison showing that voice drops do not
change the generator sequence. Similar-sounding audio alone cannot prove that fact.

## L08 — Memory groups and clocks

**Actions**

- [ ] Exercise Rhythm Memory Off/On/Locked with X Memory held unchanged.
- [ ] Exercise X Memory Off/On/Locked with Rhythm Memory held unchanged.
- [ ] Compare the available X clock choices, loop lengths and Deja Vu settings.

**Listen for:** expected retention/variation, independent group behavior and clean
transitions. Loop Length counts decisions, not bars. Locked memory is not a promise
that arbitrary parameter edits or different clocks produce identical audio.

**Pass evidence:** observations agree with documented memory behavior; record exact
modes, clocks and amounts. Link reference evidence for algorithmic identity.

## L09 — Capture, Reset and restart

**Actions**

- [ ] Compare Repeatable restarts before creating a capture.
- [ ] Capture a pattern and allow its Available indication to appear; this is not
  a timed action. Explore controls, use New Pattern, then Reset to Capture.
- [ ] Restart in Repeatable mode after editing controls without Reset.
- [ ] Compare Fresh restarts with Repeatable restarts.

**Listen for:** expected captured musical result returning with Reset, loss of
capture, or stale/unexpected sound after restart. Repeatable retains current controls
while using its restart baseline; Reset restores captured controls as well. Fresh
continues variation and need not sound identical on each restart.

**Pass evidence:** controls and sound follow the documented state transitions.
Record baseline and edited settings, capture status and listener comments. Exact
repeatability remains supported by deterministic/native comparison evidence.

## L10 — Reopen, offline export and freeze

**Actions**

- [ ] Use T091's matched state, sources, automation/MIDI and host timeline.
- [ ] Compare the corresponding real-time, offline and frozen results by listening.
- [ ] Reopen the saved Set and assess the corresponding immediate-render result;
  operator/harness preparation must not conceal a readiness defect with a manual wait.

**Listen for:** missing starts, missing or extra tails, changed pattern, pitch,
levels, or artifacts that appear only in one route.

**Pass evidence:** listener accepts the matching results and links exact files,
settings and candidate identity. T091 must separately establish its event/timing/audio
comparisons and restoration readiness. Listening does not resolve T091's outstanding
native tracing limits. Do not reuse an older build's pass as final-candidate evidence.

## L11 — Compact editor musical task (SC-004)

**Actions**

- [ ] Use the compact editor for a musical variation exercise with each drum,
  vocal and field fixture, resetting to a documented starting patch between trials.
- [ ] Produce three audibly distinct variations using only region/selection,
  timing, pitch/length and reverse controls.
- [ ] Record elapsed time per fixture, the three variations, mistakes, retries,
  confusing controls, and any scrolling/access problems.

**Pass evidence:** three audibly distinct variations within **five minutes per
fixture**, with no unintended clicks or abrupt level jumps and no observed bounds
violation. Record an actual time or clearly labelled reliable bound; do not invent
precision. Harness checks supply exact event-bound compliance. A slower or unmeasured
trial remains a failed or pending criterion, not a requirement to repeat under pressure.

## L12 — Expanded editor musical task

**Actions**

- [ ] Repeat a documented musical editing exercise in expanded view.
- [ ] Access deeper controls, switch lanes and return to the main sound controls.
- [ ] Record completion time, errors, confusing controls and audible results.

**Pass evidence:** the required controls are usable and edits produce the intended
musical result without unintended artifacts. The prepared worksheet repeats the
three-variation exercise for all three fixtures in this view as conservative coverage.
SC-004 itself requires the three fixture trials; it does not explicitly add a separate
five-minute threshold for every window size. Keep view-specific observations explicit.

## Record and close out

For every case/subcase, retain:

- Status: PENDING, PASS, FAIL or BLOCKED, with an explanation.
- Listener's actual comments, including uncertainty; never infer a listening pass.
- Source and candidate identity, exact settings/actions, and relevant saved Set or
  automation/MIDI timeline.
- Local excerpt/comparison paths where retained, plus any measured discontinuity
  or level results. Do not distribute user-owned recordings.
- Elapsed time and usability errors for musical tasks; distinguish measured time
  from user-reported bounds.
- Linked companion harness results and their scope.

T097 is complete only when prerequisite/final-candidate requirements and every
required listening/usability outcome are supported, including SC-004 and SC-008.
Unobserved or blocked coverage stays pending. A code fix requires affected cases to
be rerun against the new candidate. This document and the blank worksheet are
preparation, not acceptance evidence.
