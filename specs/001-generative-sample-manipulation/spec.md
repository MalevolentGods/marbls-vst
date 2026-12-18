# Feature Specification: Generative Sample Manipulation

**Feature Branch**: `001-generative-sample-manipulation`
**Created**: 2026-11-30
**Status**: Draft — planned and tasked; approved analysis remediation incorporated
**Input**: Create an audio sample manipulation plugin using Cobbles' controlled-randomness
concept, importing Ableton-supported audio formats and producing interesting, repeatable variations.
**Governing document**: [Constitution v1.0.1](../../docs/CONSTITUTION.md)

This first version lets a musician load one recording, divide a selected region into slices,
and explore it through three related playback lanes. Timing, slice selection, pitch,
length, and direction can vary within explicit limits. A useful pattern can be captured,
repeated, saved with its audio, and deliberately evolved. The first version includes
rhythmic slicing, reverse and repitching. Granular playback is deferred to a later feature.
The existing Cobbles/Marbles generator supplies the musical decisions; its rhythm models,
random distributions and Deja Vu behavior are retained and mapped to sample playback.

## Clarifications

### Session 2026-11-30

- Q: Which playback modes should the first version include? → A: Rhythmic slicing with reverse and repitching; granular playback later.
- Q: How closely should this plugin follow Cobbles/Marbles? → A: Reuse the Cobbles/Marbles generator, retaining its rhythm, randomness and Deja Vu behavior while mapping outputs to sample manipulation.
- Q: How should the generator outputs control sample playback? → A: X1 controls lane 1, X2 lane 2 and X3 lane 3; each signal can influence its lane's slice position, pitch, length and reverse with independently adjustable amounts.
- Q: How should samples travel with a saved project? → A: Reference source files in place by default and collect explicitly into the project; prefer Live's native Collect All and Save when qualified, with a plugin Collect Sample Into Project fallback accepted.

### Approved analysis remediation — 2026-11-30

The user approved three refinements before implementation: a 2 GiB logical source-file
limit with complete import-time accounting (U1), equal forward/reverse event duration for
the same source extent and playback speed (I1), and a strict 25% callback-deadline budget
for every required single-instance rate/buffer configuration (A1). These are explicit
specification amendments; feasibility and runtime/native qualification remain PENDING.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Import a recording and hear it (Priority: P1)

A musician loads a drum loop, vocal, instrument recording, or field recording and hears
slices without routing the plugin through another instrument.

**Why this priority**: Import and direct audio playback establish the complete basic workflow.

**Independent Test**: Load each compatibility fixture into a fresh instance, start Live,
and verify waveform, duration, channel interpretation, audible output, and unchanged source bytes.

**Acceptance Scenarios**:

1. **Given** a supported file within the stated limits, **When** it is selected with Import
   or dropped from Finder, **Then** the plugin reports loading, shows its name and waveform,
   and becomes ready without requiring the user to convert or rename the source.
2. **Given** a loaded sample and default controls, **When** Live starts, **Then** lane 2
   produces audible slices through the plugin's stereo output without incoming MIDI.
3. **Given** a sample already playing, **When** another import fails or is cancelled,
   **Then** the existing sample and settings remain usable and an actionable status appears.
4. **Given** mono or stereo source audio, **When** it is imported, **Then** mono is centered
   and stereo channel order is preserved; multichannel FLAC follows the documented exception.

### User Story 2 - Explore and shape a rhythmic variation (Priority: P1)

The musician selects a region, adjusts slices, and uses familiar randomness controls to
find a useful variation while retaining recognizable material from the recording.

**Why this priority**: Constrained exploration is the product's defining musical value.

**Independent Test**: Use a spoken-word fixture with distinguishable segments and a drum
fixture. Exercise region edits, all lanes, timing, selection, reverse, pitch and length;
verify decisions against the declared limits and audition the resulting changes.

**Acceptance Scenarios**:

1. **Given** a selected region, **When** the musician chooses an equal slice count or moves
   a boundary, **Then** the waveform shows the resulting slices and later triggers respect
   those boundaries without changing the original file.
2. **Given** the same generator state, controls and clock inputs as Cobbles, **When**
   Spread, X Bias, Steps or Diversity changes, **Then** the underlying X outputs retain
   Cobbles' distributions and correlations and the selected sample mappings remain bounded.
3. **Given** each of the seven rhythm models, **When** Rate, Rhythm Bias or Jitter changes,
   **Then** the lane-trigger timing follows that model's original gate behavior. It must
   not be replaced by a common evenly spaced clock with a new coin-toss rule.
4. **Given** zero pitch/length modulation and fixed forward or reverse playback, **When**
   a slice triggers, **Then** its length, direction and transposition match the manual settings.
5. **Given** overlapping playback, **When** region or boundary edits are applied,
   **Then** existing events finish their original read regions and subsequent events use
   the edited regions, without unintended clicks or an invalid read position.
6. **Given** known low, middle and high X values, **When** each lane's mapping amounts
   are tested at zero and full scale, **Then** slice index, pitch, source length and direction
   match the mapping rules. Changing one lane's amounts does not change another lane or
   the underlying X outputs; matching X values and controls yield matching mapped decisions.

### User Story 3 - Capture a pattern and evolve it deliberately (Priority: P1)

The musician captures a useful phrase, repeats it in an arrangement, then unlocks only
its rhythm or sound choices to explore variations without losing the captured baseline.

**Why this priority**: Random discovery must lead to material that can be used again.

**Independent Test**: Capture the generator and patch, replay the same host timeline,
then vary the original Rhythm Memory and X Memory modes independently. Compare raw
control outputs with Cobbles and compare rendered events/audio under the repeatability contract.

**Acceptance Scenarios**:

1. **Given** an initialized generator, **When** Capture Pattern is requested, **Then** the
   next complete processing boundary supplies a restartable generator/patch snapshot,
   without requiring an artificial complete step pattern or changing its memory modes.
2. **Given** both memory groups Locked and unchanged controls/clock inputs, **When** the
   engine continues, **Then** its remembered decisions follow Cobbles' locked-loop behavior;
   no additional independent randomness is introduced by sample mapping.
3. **Given** Rhythm Memory Locked and X Memory On, **When** Deja Vu moves away from its
   center, **Then** X decisions evolve according to the original engine while rhythm
   memory remains locked. The converse preserves X memory while rhythm memory evolves.
   Different rhythm/X clocks may change their audible alignment, just as in Cobbles.
4. **Given** later edits or a New Pattern action, **When** Reset to Capture is selected,
   **Then** the captured region, slice map, controls and full generator state return together;
   exploration has not overwritten the captured baseline.
5. **Given** a captured state and Repeatable playback, **When** the same host timeline,
   automation, MIDI, processing configuration and sample are used, **Then** save/reopen
   and offline rendering reproduce the same musical decisions.

### User Story 4 - Save, move, and recover the sound (Priority: P1)

The musician saves a Live Set, moves the work to another supported machine, or recovers
from missing audio without silently changing the sound or damaging the original recording.

**Why this priority**: Session recall and media ownership are essential to using the plugin in a song.

**Independent Test**: Save/reopen with external references, explicitly collect samples into
an isolated project, then move that project with the originals unavailable. Also exercise
portable presets and missing, changed, truncated and incompatible files with known identities.

**Acceptance Scenarios**:

1. **Given** a successfully imported external sample, **When** the set is saved normally,
   **Then** it retains a reference and audio identity without permanently copying the source
   or embedding its audio. If the original later moves or disappears, already-loaded
   playback can continue from memory, but reopening requires relinking unless it was collected.
2. **Given** a saved set whose referenced source or collected copy is unavailable, **When** it reopens,
   **Then** the plugin preserves its controls and pattern, displays Missing Sample, and
   produces silence until the correct sample is relinked or deliberately replaced.
3. **Given** a missing sample, **When** Relink selects matching audio, **Then** the saved
   sound becomes available; a nonmatching file cannot be silently accepted as the original.
4. **Given** Save Portable Preset, **When** the resulting file is opened on another
   supported installation, **Then** the sample, slices, controls and captured/working
   pattern state are restored without the source machine's files.
5. **Given** an existing destination or an interrupted/corrupt preset write, **When** save
   or load fails, **Then** no existing valid preset or active playable state is partially replaced.
6. **Given** an external reference, **When** the user collects through qualified native
   integration or the plugin's Collect Sample Into Project fallback, **Then** a verified
   project-local copy is created without altering the source, and the plugin reference
   switches only after success. The fallback uses a user-selected Live Project destination
   for the current instance and tells the user to save the Live Set; after that save,
   reopening uses the collected copy.
7. **Given** a collected project, **When** the full project folder is moved and the external
   originals are unavailable, **Then** its audio is recovered from the project-local media
   using the qualified project-root resolution or folder-relink workflow, with no sound change.
8. **Given** collection is cancelled, disk space is exhausted, or a destination name already
   belongs to different content, **When** collection cannot finish safely, **Then** the
   existing reference and playable state survive and unrelated files are not overwritten.

### User Story 5 - Perform and arrange safely in Live (Priority: P2)

The musician automates the sound, triggers lanes from MIDI when desired, and renders an
arrangement while the plugin responds predictably to transport and device changes.

**Why this priority**: These integrations extend the core sound-discovery workflow into performance.

**Independent Test**: Use a Live Set containing automation, MIDI triggers, loops and four
instances; exercise stop, seek, bypass, device changes, save/reopen and offline render/freeze.

**Acceptance Scenarios**:

1. **Given** Host triggering, **When** Live stops or bypass is enabled, **Then** no further
   playback events begin and sounding audio fades to silence within 50 ms.
2. **Given** MIDI triggering with all lanes enabled, **When** notes 36, 38 or 42 arrive,
   **Then** they trigger
   lanes 1, 2 or 3 respectively; unrelated notes produce no sound and host clock events do
   not also trigger the lanes. MIDI triggering remains usable with transport stopped.
3. **Given** several instances, **When** one imports audio or changes its pattern,
   **Then** other instances' sample state and random decisions are unaffected.
4. **Given** the reference workload, **When** playback runs for 30 minutes while controls
   are automated and one instance loads a replacement, **Then** there are no crashes,
   hangs, non-finite output, or plugin-attributable audio dropouts.
5. **Given** Repeatable playback, **When** a set is frozen or rendered offline,
   **Then** musical decisions agree with the corresponding real-time pass within the
   timing and audio tolerances specified below.

### Edge Cases

- Empty, truncated, unsupported, encrypted/protected, malformed, zero-duration or oversized
  files are rejected with a reason; the prior usable sample is retained. Silent audio is
  valid and its silence is not reported as a decoding failure.
- Audio shorter than the requested slice count permits fewer slices. Each slice contains
  at least one source frame; boundaries cannot cross and regions cannot be empty.
- Files and host sessions may use different sample rates. Source duration and intended
  pitch must remain correct; the generator's control rate must not limit audio bandwidth.
- A second import cancels/supersedes the earlier request; only the most recently requested
  valid result may become active. Closing the editor must not cancel an accepted import.
- Changes to files with the same name, missing media, damaged state and interrupted writes
  follow the recovery rules; names and paths alone do not establish sample identity.
- Parameters at extremes, non-finite source samples, high event density and exhausted
  playback capacity follow the explicit safety policies; they must not destabilize Live.
- Zero-length/variable host blocks, tempo changes, loop wraps, repeated state restoration,
  bypass, device reinitialization and simultaneous lane triggers follow stable event ordering.
- Importing a replacement resets its region and slice map and invalidates the old capture;
  it does so only after successful import and an explicit replacement action. Relinking a
  matching sample preserves the existing region, slice map and capture.

## Requirements *(mandatory)*

### Functional Requirements

| ID | Requirement | Acceptance reference |
|----|-------------|----------------------|
| FR-001 | The plugin MUST produce stereo audio directly from one imported sample per instance, with no required downstream instrument. | US1.2; SC-001 |
| FR-002 | Import MUST support the complete target matrix below through a file chooser and single-file Finder drag/drop. | US1.1/4; SC-002 |
| FR-003 | Import MUST show loading/ready/error states, allow cancellation, and preserve prior usable state until a valid replacement is ready. | US1.3; edge cases; SC-003 |
| FR-004 | Import and ordinary Live Set save MUST leave source files in place and preserve their bytes, storing references and verified audio identity rather than a permanent managed copy or embedded sample. | US1; US4.1; SC-003 |
| FR-005 | Users MUST see file name, duration, channel count, waveform, selected region, slice boundaries and current playback positions. | US1.1; US2.1; SC-001 |
| FR-006 | Users MUST select a nonempty source region, choose 1–64 equal slices, move interior boundaries and audition a selected slice. | US2.1/5; SC-004 |
| FR-007 | Three independently enabled playback lanes MUST share the sample and provide level and pan controls. Default routing and event order MUST follow the musical contract. | US2.3; SC-004 |
| FR-008 | Host timing and t1/t2/t3 lane triggers MUST retain the Cobbles/Marbles rhythm models, clock ratios, bias and jitter behavior. | US2.3; US3.2/3; SC-004/005 |
| FR-009 | Each lane MUST map its corresponding X output to slice position, pitch, length and reverse through separate per-lane amounts, with the defined bounds, defaults and playback feedback. No other lane's X or Y may be substituted. | US2.2/4/6; SC-004 |
| FR-010 | Deja Vu, Loop Length, Rhythm Memory and X Memory MUST retain their original Off/On/Locked and fresh/loop/shuffle semantics. | US3.2/3; SC-005 |
| FR-011 | Capture, Reset to Capture and New Pattern MUST preserve the distinction between captured baseline and working exploration. | US3.1/4; SC-005 |
| FR-012 | Repeatable playback MUST restore all state affecting the promised result, including random choices outside the reused generator's memory. | US3.5; SC-005 |
| FR-013 | Host starts, seeks and loop wraps MUST use the stated restart rules; stop, bypass and Panic MUST stop generated sound within 50 ms. | US5.1; SC-007 |
| FR-014 | MIDI triggering MUST support the three specified notes and velocity, with no unintended note-through or MIDI output requirement. | US5.2; SC-007 |
| FR-015 | Continuous performance controls and declared switches MUST be automatable; editor operations and momentary actions MUST follow the automation exclusions below. | US5; SC-007 |
| FR-016 | Live Set state MUST retain controls, region, slices, working/captured patterns, random state and media identity. Unsupported state MUST be rejected without partial application. | US3.5; US4.2/5; SC-006 |
| FR-017 | Missing media MUST be visible and safely silent, with content-checked relinking and separate intentional replacement. | US4.2/3; SC-006 |
| FR-018 | Save/Load Portable Preset MUST transfer the full patch and audio; save failure MUST retain the previous valid file and active state. | US4.4/5; SC-006 |
| FR-019 | Audio boundaries and continuous parameter changes MUST be smoothed; output MUST obey the level and non-finite policies below. | US2.5; SC-008 |
| FR-020 | Resource exhaustion and oversized input MUST obey the stated limits, preserve responsiveness, and display the limiting condition. | edge cases; SC-003/009 |
| FR-021 | Random state, sample ownership and controls MUST be independent between instances. | US5.3; SC-005/009 |
| FR-022 | Native playback and offline render/freeze MUST preserve the same event decisions under the repeatability conditions. | US5.5; SC-005/007 |
| FR-023 | Core import, editing, playback, recall, project collection and portable-preset operations MUST function offline without uploading recordings. | US1–US4 with networking unavailable; SC-006/011 |
| FR-024 | User guidance MUST explain external references, explicit project collection, portable presets, missing media, pitch/duration coupling, restart behavior, limits and qualified host/format coverage. | US1–US5 task walkthroughs; SC-001/006/011 |
| FR-025 | The existing Cobbles/Marbles generator MUST be reused and its observable gate/control behavior checked against the pinned Cobbles reference; sample mapping MUST NOT introduce a competing random sequencer. | US2.2/3; US3.2/3; SC-010 |
| FR-026 | Explicit collection MUST create verified project-local media, preserve originals, update references recoverably, and support project relocation. Prefer qualified native Collect All and Save integration; a plugin Collect Sample Into Project action is an accepted fallback. Native coverage MUST NOT be claimed without an observed host integration test. | US4.6/7/8; SC-011 |

### Audio Import Compatibility *(mandatory)*

The initial qualification target is **Ableton Live 12.2.7, native Apple Silicon, on macOS
26.6.2**: the versions observed locally on 2026-11-30. This selects a test target, not a
claim that this new plugin has passed. Additional OS/Live versions require their own evidence.

The matrix is based on [Ableton's supported audio formats](https://help.ableton.com/hc/en-us/articles/211427589-Supported-Audio-File-Formats),
checked 2026-11-30. The page is a current support reference; qualification MUST also confirm
acceptance in the selected installed Live version. Any discrepancy is recorded and resolved
before claiming parity, without silently removing an accepted format from this feature.

| Container / encoding | Required coverage | Fixture family |
|----------------------|-------------------|----------------|
| WAV PCM | Mono/stereo; 8/16/24/32-bit integer and 32-bit float, little endian | FMT-WAV |
| AIFF / AIFF-C PCM | Mono/stereo; 8/16/24-bit integer in supported byte orders, 32-bit float big endian | FMT-AIFF |
| Native FLAC | Lossless 8/16/24-bit mono/stereo; multichannel files import front left/right with a visible notice | FMT-FLAC |
| Ogg Vorbis | Mono/stereo Vorbis streams | FMT-OGG |
| MP3 | MPEG-1/2 Layer III; mono/stereo; constant and variable bitrate fixtures | FMT-MP3 |
| M4A / MP4 audio | AAC and ALAC; mono/stereo with codec-valid attributes | FMT-M4A |

Supported source rates extend through 192 kHz where valid for the encoding. Qualification
covers 44.1/48/96/192 kHz where the codec permits them, plus valid lower-rate cases. AIFF-C
`.aifc` and AIFF `.snd` aliases MUST load without renaming originals. Recognized MP3 audio
inside a misleading `.wav` name MUST use its actual content. Standalone AAC `.aac` import
is included as an explicit convenience extension and requires its own FMT-AAC fixtures.

Ogg FLAC, Opus, split-stereo pairs, non-FLAC multichannel audio and unsupported compressed
PCM variants are outside the target matrix and MUST produce an actionable rejection.
Video playback is out of scope; an MP4 with one supported audio track imports that track.
Files containing multiple audio tracks are rejected with a request to extract one track.
The 2 GiB source-file limit in SR-001 includes all container bytes, metadata, padding and
non-audio tracks. Otherwise valid files above that limit are rejected even when their
playable audio fits the duration and decoded-memory limits.

Each family requires codec-valid fixtures for its stated attributes, malformed/truncated
counterparts, a known duration/channel interpretation, and a decoded-content comparison.
For lossless files, compare against reference audio to within one source quantization step
or 1e-6 full scale for floating-point material. For lossy files, compare against an
independently decoded reference after documented encoder-delay/padding alignment: duration
must agree within one decoded sample frame (one sample per channel) and normalized RMS difference must not exceed 0.001.
These are qualification requirements, not current results. Protected media is rejected.

### Musical Behavior and Recall *(mandatory)*

**Playback scope.** One sample feeds three lanes. The default region is the complete
sample and initially has 16 equal slices, reduced for extremely short audio. Lane 2 is
initially enabled; lanes 1 and 3 are disabled. Triggered events play once, with no wrap
outside their slice. Region edits affect subsequent events; successful sample replacement
fades the old sample and initializes the new region without blending unrelated state.
Audition plays the selected slice once, forward at lane 2's base Transpose and Length with
lane-2 level/pan and the selected fades/output. It ignores random variation, does not
advance pattern memory or random state, and is available only while transport is stopped
and no MIDI-triggered events are sounding.

**Generator behavior.** The original t generator, X/Y generator and shared random state
remain the musical core. Host mode uses Cobbles' host synchronization and original clock
ratios; rising edges of t1/t2/t3 trigger the corresponding enabled playback lanes. Muting
lanes or dropping audio events under overload must not change generator advancement.
The generator must produce the same raw gates and control values as the pinned Cobbles
reference for equivalent inputs, including its documented host adaptations and safety fixes.
This is fidelity to the software generator, not electrical hardware emulation.

**Generator controls.** Normalized values below retain the original response curves and
meanings. The UI may show percentages for 0–1 values, but must not reinterpret them as
linear event probabilities. Defaults follow the inspected Cobbles generator controls.

| Control | Range / default | Observable behavior |
|---------|-----------------|---------------------|
| Rate | -60…+60; 0 | Original clock division/multiplication in Host mode; not a replacement list of beat intervals. |
| Clock Range | Slow /4, Normal, Fast x4; Normal | Original clock ranges. |
| Rhythm Model | Coin toss, Clusters, Drums, Independent, Divider, Three states, Markov; Coin toss | All seven original rhythm algorithms. |
| Rhythm Bias / Jitter | 0–1 / 0–1; 0.5 / 0 | Original model-dependent bias and steady-to-chaotic timing behavior. |
| Deja Vu | 0–1; 0.5 | Left half moves from fresh decisions toward repetition; center locks; right half increasingly shuffles remembered material. |
| Loop Length | 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16; 8 | Original random-decision memory length; not a fixed number of bars or playback events. |
| Rhythm Memory / X Memory | Off, On, Locked; both Off | Off bypasses that group's Deja Vu; On follows Deja Vu; Locked fixes that group at the original center behavior. |
| Spread / X Bias | 0–1 / 0–1; 0.5 / 0.5 | Original X distribution shaping and bias; full spread is not uniformly random slice selection. |
| Steps | 0–1; 0.65 | Original smoothing, sample-and-hold and weighted quantization behavior. |
| X Range | 0 to 2 V, 0 to 5 V, -5 to 5 V; -5 to 5 V | Original control-value ranges; sample mappings must explicitly account for the selected range. |
| Diversity | Identical, Bump, Tilt; Identical | Original relationships among X1/X2/X3; the outputs are not replaced with independent draws. |
| Scale | Major, Minor, Pentatonic, Pelog, Bhairav, Shri; Major | Original factory-scale quantization; scale learning remains outside v1. |
| X Clock in Host mode | Each t output, All from t1/t2/t3; Each t output | Original choices for clocking X; lane audio triggers still come from their corresponding t gates. |

Gate Width and Width Variation retain the original generator defaults of 0.5 and 0 and
are not v1 performance controls: sample events play once rather than being cut off by
gate falling edges. Y remains part of the original generator state and is independent of
Deja Vu; locking Rhythm Memory and X Memory does not freeze Y. External pitch/CC sampling
is not exposed in v1. Any unused original controls retain documented defaults rather than
changing the source algorithms. Reference tests must cover the exposed controls and modes.

**Playback controls and output mapping.** X1 feeds lane 1, X2 lane 2, and X3 lane 3.
Each lane has its own manual bases and modulation amounts; all four mapped properties
within that lane derive from the same sampled X value, so their motion is correlated.
There is no assignable source matrix, shared X-per-property routing, or Y-to-audio mapping
in v1. Y remains unchanged inside the generator and captured state, but cannot make the
sample sound evolve independently of X Memory.

Trigger source remains Host/MIDI (default Host). Each lane has enable, level (-60…0 dB,
default 0 dB), pan (-100…+100%, default center), and the controls below. Only lane 2 is
initially enabled. Output is -60…0 dB (default -12 dB). Global fade in/out are 1–100 ms
(default 5 ms each), shortened to fit very short events. Playback restart is Repeatable/Fresh
(default Repeatable). Capture, Reset, New Pattern and Panic remain momentary actions.

For the following user-visible mapping rules, `v` is that lane's original X output in
volts; `u` is its position in the selected X Range, clamped to 0–1: `(v - low)/(high - low)`.
Percent amounts are expressed as 0–1 in the rules. These values are observed without
modifying the generator. Every event reads one X value for all its mapped properties and
holds the resulting slice, pitch, length and direction until that event ends.

| Per-lane control | Range / default | Observable mapping |
|------------------|-----------------|--------------------|
| Trigger Mode | Rhythm / Beat / Random; Rhythm | In Host mode, use the lane rhythm gate, fixed beat interval, or independent random beat gaps. Every event reads current X; the original generator continues running. |
| Beat Interval | 1/8, 1/4, 1/2, 1, 2, 4 quarter-note beats; 1 | Fixed Beat joins this host grid. Random chooses each next gap uniformly from all six values, independently per lane. |
| Polyphony | Integer 1–8; default 8 | Maximum admitted overlapping voices in this lane, including releases and audition. At capacity skip new triggers without stealing. Lowering the limit lets existing voices finish; new events wait until the active count falls below the limit. Saved and automatable; independent of X. |
| Position / Position Amount | 0–100% / 0–100%; 50% / 100% | Position sets the center; amount scales bipolar movement from X around it. At zero amount, one fixed slice is selected. At full amount and centered Position, the full X range maps across all slices. |
| Transpose / Pitch Amount | -24…+24 semitones / 0–100%; 0 / 0% | Add `12 × v × amount` semitones to the base, clamped to -24…+24 total. At full amount, one volt contributes one octave before clamping. |
| Length / Length Amount | 1–100% of slice / 0–100%; 100% / 0% | Higher X shortens the event's source extent from the manual maximum toward 1% of the slice. Zero amount preserves the manual Length. |
| Direction / Reverse Amount | Forward or Reverse / 0–100%; Forward / 0% | Amount selects an upper portion of the X range that flips the base direction. Zero never flips; 100% always flips. This is a threshold, not an independent probability. |

With `N` slices, normalized Position `B`, and Position Amount `A`, selection uses
`r = clamp(B + A × (u - 0.5), 0, 1)` and slice index `min(N - 1, floor(r × N))`, starting
at index zero. Changing the slice count remaps the same value inside the new valid bounds.
Length fraction is `clamp(L × (1 - A × u), 0.01, 1)`, with manual Length fraction `L` and
Length Amount `A`. Direction flips exactly when Reverse Amount `A > 0` and `u >= 1 - A`.
Positive X therefore can select later slices, raise pitch, shorten length and flip direction,
with each effect independently disabled or scaled by its amount. Clamp endpoints are part
of the contract; no additional semitone rounding is applied after pitch mapping.

The original Spread, X Bias, Steps, Diversity, Scale and memory controls shape the source
values. Their quantization and smoothing remain intact; mapping amounts can scale or clip
those values, so Scale is not a separate post-mapping pitch quantizer. No extra random draws
are made for position, pitch, length or reverse. Mapping controls are saved per lane and
are automatable. At zero amounts, changes to X do not change that lane's manual sound settings.

**Pattern memory and capture.** Working Pattern means the actual evolving generator state,
including its clocks, random history and per-group memories; it is not a new grid sequencer.
Rhythm Memory and X Memory lock their respective original decision streams. Their clocks
may differ, and Loop Length is not a promise of an equally long loop of rendered audio.

Capture stores a complete generator snapshot together with sample identity, region, slice
map, playback mappings and controls at the next complete processing boundary. If processing
is stopped, the latest complete state can be captured without waiting for a future trigger.
Capture does not force either memory mode to Locked and does not record the preceding audio
as a loop. It retains all state affecting future decisions, including Y even when unused.
A pending indicator remains until the snapshot is accepted. Reset restores the captured
patch and generator state; no invented step-1 counter is inserted into the original engine.
New Pattern reseeds working exploration while retaining the captured baseline for Reset;
with no capture it also establishes the initial restart point. Reset is disabled until a
capture exists. Successful intentional sample replacement invalidates the prior capture.
Live Set saves retain working and captured state, including before another audio block runs.

**Pitch and time.** Transposition changes playback speed and duration together: +12
semitones plays twice as fast, -12 plays half as fast. Host timing controls event starts,
not time stretching of the source. Forward events begin at their slice start; reverse
events begin at its end. Length controls how much source material is read before stopping.
For the same source extent, pitch and source/host rates, forward and reverse events MUST
have identical output-frame counts unless interrupted by a defined safety transition.
Duration is the selected source duration divided by playback speed, rounded up to a whole
host output frame; direction MUST NOT shorten it. At equal source/host rates, a 100-frame
extent at -24 semitones lasts 400 output frames in either direction. A one-output-frame
event is silent under the envelope policy; a one-source-frame slice may last multiple
output frames and is not unconditionally silent.
Source BPM detection, beat-warping and independent pitch/time manipulation are not included.

**Host lifecycle.** With Repeatable, host start, seek or loop wrap restores the captured
engine restart state (or initial restart state if no capture exists) and establishes host
phase at the destination using Cobbles' host bridge. It does not force a gate at the seek
position or replay skipped time. Fresh retains evolving state across these events. Both
modes fade existing audio events at a discontinuity; sounding tails are not persisted.
Tempo changes affect the original host-synchronized generator, not playback speed of
already sounding slices. Ordinary transport restarts retain current controls; Reset alone
restores the full captured patch. Equivalent current controls and timelines are therefore
part of the repeatability contract.

A host stop transition fades events and pauses Host-mode generation; later MIDI note-ons
may trigger in MIDI mode while transport is stopped. Bypass pauses generation and fades
to silence; resumption follows Playback restart. Panic silences voices and suspends new
events until the next Host start or accepted MIDI note-on in the corresponding mode.
Device reinitialization clears sounding and scheduled events, retains the patch and applies
the selected restart behavior. Actual processing delay and maximum residual playback
duration must be reported to Live for compensation and render-tail handling.

**MIDI behavior.** Notes 36/38/42 still request playback from enabled lanes 1/2/3, with
velocity controlling event level. MIDI mode uses an adapter around the original generator:
each distinct accepted note-on timestamp supplies one external clock event through the
existing MIDI-trigger path; X uses its original external-clock mode. The resulting X
values are sampled for the requested lanes after the documented generator bridge delay.
Original t gates continue to be generated but do not also trigger audio in this mode.
This bypasses t-gate audio triggering, not the t/X generator algorithms or memory semantics.

Simultaneous accepted notes share one clock event and are processed in lane order; duplicate
notes for a lane use the last velocity. Unrelated notes and zero-velocity note-ons do not
clock or trigger playback. Note-offs do not truncate one-shot sample events. MIDI timing
and selected lanes are authoritative; Rhythm Memory does not replace incoming note times.
X Memory retains its original behavior. Switching trigger source fades audio and follows
Playback restart. Reference tests compare the generator under the same external clock
inputs; no custom shared pattern-step counter or independent random sequencer is added.
No MIDI output is required.

**Automation and recall.** Exposed generator controls, playback controls, lane enable,
Trigger source and Playback restart are automatable. File operations, region/slice editing,
and Capture/Reset/New Pattern/Panic remain editor actions. Generator parameter changes
follow the original engine response; they do not clear or refill a substitute event table.
Sample mapping or slice-map changes affect future playback events without altering the
underlying generator's history. Level/pan/output changes are smoothed on sounding events;
fade settings apply to new events. Captured state remains recoverable with Reset.

Repeatability requires identical sample content, patch, generator snapshot, host position,
tempo, automation/MIDI timeline, plugin version, host sample rate and decoded reference.
Within resource limits and without overload, block partitions must not change decisions:
identities and values agree exactly, event times agree within one host sample, and aligned
same-platform audio differs by no more than 1e-5 full scale per sample. Core gate/control
reference comparisons are separate from audio tolerances. No cross-platform bit-identical
audio claim is made. Failed saved-state loads retain the previous usable patch.

**Media and portability.** The default is reference-in-place import. Neither import nor
ordinary Live Set save creates a permanent plugin-managed sample library or embeds sample
audio in the set. State contains the full patch, source location and verified audio identity.
Temporary decoding/analysis caches and the loaded playback buffer are allowed, but are not
promised backup copies and must not be required for project portability. Source edits must
not silently replace the audio used by an already-loaded patch; on reopening, changed or
missing content requires visible recovery rather than accepting the same pathname blindly.

Collection is explicit: the user requests copies inside the Live Project's sample folder,
with originals left intact. A collected reference records project-relative location and
verified content identity. Reference replacement follows successful copy verification and
recoverable state publication; cancelled or failed collection preserves the previous usable
reference. Existing matching media can be reused, but different content must receive a
nonconflicting destination. Unsaved sets require a project destination before collection.
Moving the project must recover the collected media without the external originals. If
its new root cannot be discovered through a qualified host integration, a project-folder
relink action may identify the relocated root; all candidate media are identity-checked.

[Ableton's Collect All and Save documentation](https://help.ableton.com/hc/en-us/articles/209775645-Collect-All-and-Save)
describes normal saves as references and explicit collection into the Project folder
(checked 2026-11-30). This is the intended media-management model. Direct collection of
files referenced only inside this plugin by Live's own command is not yet qualified; the
documentation and source inspection performed so far do not establish that integration.

Prefer Live's native Collect All and Save integration when it can be qualified. If that
integration is unavailable or unqualified, v1 may provide **Collect Sample Into Project**
in the plugin instead. This fallback collects the current instance's sample into a
user-selected Live Project destination, verifies the copy and updates the plugin's media
reference. It then tells the user to save the Live Set so the updated reference persists;
it does not claim to collect other instances or save the whole set itself. The fallback
must pass the same media-safety and relocation requirements. Successful fallback
qualification satisfies v1 collection acceptance without requiring native-command support;
user guidance must identify the supported collection route.

Portable presets remain an additional explicit packaging action, not the ordinary save
behavior: Save Portable Preset creates a self-contained patch and playable sample only
when requested. Loading one references the portable file as the audio source and decodes
its contained audio for playback; it does not silently create a permanent sample library.
Explicit project collection may extract that audio as verified playable media. Relink
accepts matching audio only; changed audio requires Replace Sample. Existing export files
require explicit overwrite confirmation and recoverable publication. Automatic deletion
of user originals, collected files or potentially referenced media is outside v1.

### Safety and Resource Requirements *(mandatory)*

These are the first-version acceptance budgets, including the approved refinements above.
Implementation and qualification must verify feasibility and record the reference machine;
any changed product limit requires a visible spec amendment.

| ID | Limit or behavior | Acceptance |
|----|-------------------|------------|
| SR-001 | Imported source files MUST have a logical file length <=2 GiB (2,147,483,648 bytes), including metadata, padding and non-audio tracks. Duration MUST be <=300 seconds and decoded playable sample data <=512 MiB per instance. Exceeding any limit rejects the import without truncation or replacement of the previous usable patch. | Exactly-at-limit and over-limit fixtures for file bytes, duration and decoded memory are accepted/rejected correctly; prior sample survives rejection. |
| SR-002 | Up to 8 simultaneous playback events per lane, 24 per instance, including releases. A new event at capacity is skipped, decisions still advance, and an overload indicator appears. | Dense triggers never exceed caps or alter subsequent random-state progression. |
| SR-003 | Plugin-owned memory remains within 768 MiB steady state and 1.5 GiB during one replacement per instance; failed reservation rejects the replacement. | Maximum-size sample and repeated replacement stress remain bounded. |
| SR-004 | Maximum 1,024 pending event/control entries per instance; excess triggers are discarded with an overload indication. Stop/bypass/Panic/reset remain effective. | Event floods cannot grow storage, hang the host or prevent sound shutdown. |
| SR-005 | Host rates: 44.1, 48, 88.2, 96, 176.4 and 192 kHz; host blocks 1–65,536 frames for real-time/offline operation, including variable partitions and zero-frame notifications. | Correct duration/pitch and repeatable decisions across configurations; zero-frame calls generate no audio. |
| SR-006 | A larger-than-supported block or invalid processing configuration results in bounded silence and a visible unsupported-configuration status, with recovery on supported reinitialization. | No invalid access, runaway processing or persistent failure after reinitialization. |
| SR-007 | Output sample peaks cannot exceed -1 dBFS; non-finite source samples become silence with a warning, and non-finite runtime output cannot reach the host. | Full-scale/malformed fixtures and maximum overlap remain finite and under the ceiling. |
| SR-008 | UI acknowledges import/cancel/control actions within 100 ms; a 30-second stereo 48 kHz PCM file becomes playable within 2 seconds and the maximum supported file within 30 seconds on the reference SSD. Import time includes queue/retirement waits, probing, complete-file hashing, decoding, validation, waveform preparation and readiness publication. A timeout preserves the previous patch and reports failure; it does not satisfy performance acceptance. | Timed tests include supported files at the 2 GiB boundary with large container overhead and all preparation stages; progress/cancel remain available during work. |
| SR-009 | Four instances at 48 kHz/128-frame buffers, three lanes and up to 24 events each run for 30 minutes. One instance runs separately for 30 minutes at 48 kHz/128 frames under the workload below. Every observed callback duration MUST be strictly less than `0.25 * blockFrames / hostRate` seconds, with no attributed dropout, crash, hang or non-finite output. | Native timing and dropout evidence uses unrounded thresholds and complete timing samples; the four-instance workload includes automation and one concurrent replacement. |
| SR-010 | Stop, bypass, Panic, source switching and device reinitialization produce bounded transitions; existing events release within 50 ms while processing continues. | Lifecycle fixtures and listening; no stale events resume after reinitialization. |

The reference workload uses 30-second stereo recordings at 120 BPM, varied pitch/direction,
and control automation; a separate maximum-size import test covers SR-001/SR-003/SR-008.
The plan records the exact Apple Silicon hardware, memory, storage, audio device and driver.
Single-instance SDK checks cover all 18 combinations of the six supported host rates
and 64/128/512-frame buffers. Native timing requires three enabled lanes, workload sufficient to reach
24 simultaneous voices, varied pitch/direction and automation. The single-instance Live run uses the same
strict 25% callback-deadline rule as the four-instance workload. The December 15
scope change limits native timing claims to 48 kHz and 128 frames. Missing timing samples
invalidate timing acceptance. Unavailable hardware produces BLOCKED status; an observed
threshold violation produces FAIL. Compare unrounded thresholds; rounded microsecond
values are for display only. Performance feasibility remains PENDING until measured.

All processing performed during an audio deadline must remain bounded and independent of
file decoding, storage access, user-interface work or waiting on another thread, as required
by Constitution III. The plan defines measurable enforcement and ownership details.

### Key Entities

- **Referenced Sample**: Source file or portable-file audio reference, verified audio
  identity, duration, sample rate, channel interpretation and import status. Source ownership
  remains with the user; decoded playback memory is transient.
- **Collected Sample**: Verified project-local media created by explicit collection,
  retaining source provenance, project-relative reference and the same playable identity.
- **Region and Slice Map**: Selected source interval and ordered nonempty slice boundaries;
  saved with the patch and associated with a specific sample identity.
- **Playback Lane**: Lane identifier, fixed corresponding X source, independent manual
  sound bases and modulation amounts, enable/level/pan controls and transient sounding events.
- **Working Pattern**: Original t/X/Y generator state, clock phases, decision histories,
  memory modes and random state; may evolve as the musician explores.
- **Captured Pattern**: Explicitly retained baseline patch and restart state; replaced only
  by Capture or intentional sample replacement, not ordinary exploration.
- **Plugin State**: Versioned patch, working/captured state and media references saved by
  Live; excludes in-flight imports, pending editor gestures and currently sounding events.
- **Portable Preset**: Self-contained patch plus playable sample, validated before use.
- **Qualification Record**: Build/environment, fixture identities, conditions, measured
  outcomes, evidence location and distinct automated/native/listening/release status.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A musician unfamiliar with the plugin can import a supported fixture and hear
  it within 60 seconds using the quickstart, with no second instrument or manual conversion.
- **SC-002**: Every required format/attribute fixture passes import, duration, channel and
  decoded-content checks; every rejection fixture fails safely with a stated reason.
- **SC-003**: Source content remains unchanged in 100% of import/edit/save/recovery tests;
  cancelled, corrupt or over-limit imports preserve the preceding playable patch.
- **SC-004**: For drum, vocal and field-recording fixtures, users can produce three audibly
  distinct variations using only region/selection, timing, pitch/length and reverse controls
  within five minutes per fixture; every generated event respects the configured bounds.
- **SC-005**: Ten captured-state replays of a 16-bar host timeline, including transport
  restarts, loop wraps and save/reopen, reproduce event decisions/audio within the declared
  tolerances. Rhythm/X memory mode changes retain the original engine's respective behavior,
  including their clock relationships; a locked group is not replaced by a custom event loop.
- **SC-006**: Ten portable-preset round trips on a clean installation restore matching
  audio and patch behavior without original paths or an automatically created media library.
  Missing/corrupt/changed media and state fixtures follow documented offline recovery.
- **SC-007**: All native lifecycle, automation and MIDI scenarios pass on the named target;
  stopping generated sound meets the 50 ms limit and offline renders match repeatable playback.
- **SC-008**: Controlled constant-level boundary fixtures with default fades have no
  boundary-induced adjacent-sample jump above 0.01 full scale at 48 kHz. Native listening
  finds no unintended clicks or abrupt level jumps in the documented musical fixtures;
  intentional source transients are distinguished from playback defects.
- **SC-009**: All resource/response limits pass their boundary tests, and the declared
  sustained workload completes without crashes, hangs, non-finite output or attributed dropouts.
- **SC-010**: Gate and X/Y reference comparisons pass for all seven rhythm models, exposed
  clock/control choices, decision-memory lengths and Deja Vu extremes. New sample mappings
  introduce no independent random decision stream and do not change the reference outputs.
- **SC-011**: Ten explicit collection-and-project-move trials restore matching sample
  identity and patch behavior with originals unavailable. Normal import/save creates no
  permanent audio copy; cancellation, disk-full and filename-conflict trials preserve source
  files, existing project files and the previously usable reference. Native Live command
  integration and the plugin fallback receive separate qualification results; at least one
  route must pass. Fallback trials include destination selection, collection, Live Set save
  and reopen before project relocation.

### Qualification Evidence *(mandatory)*

This specification defines acceptance requirements; it is not implementation evidence.
Runtime checks initially remain **PENDING**. Record each result as PASS, FAIL, PENDING,
BLOCKED or justified NOT APPLICABLE, with exact build, OS/CPU/Live versions, source fixture
identities, sample rates, buffers, workload, audio device and evidence paths.

Behavioral changes require red-green-refactor evidence under Constitution V. Automated
control/render/import/recovery tests, native Ableton execution, human listening, and release
qualification must have separate records. Native tests include scan/load, editor open/close,
transport, automation, MIDI, bypass, session reopen, project collection/relocation,
portable/missing media, multiple
instances, offline render/freeze and device reconfiguration. Repeatable fixture comparisons
must state timing/audio tolerances; listening records must identify the listener and material.

A required unresolved check blocks its corresponding support or release claim. A prototype
may demonstrate a subset while clearly identifying missing format coverage or qualification;
that subset does not replace this specification. The plan must establish test fixtures and
measurements before implementation, with dependency and asset provenance under Constitution VII.

## Assumptions

- **A-001 — Confirmed first-version focus**: The user selected rhythmic slicing, reverse
  and repitching during clarification on 2026-11-30. Granular playback is deferred to a
  later feature.
- **A-002 — Capacity**: One sample, three lanes, 1–64 slices and the resource budgets above
  are proposed bounded defaults, not inherited restrictions of Cobbles or Ableton.
- **A-003 — Target**: Qualification begins with the installed Live 12.2.7/macOS 26.6.2 on
  Apple Silicon. There is no implied Windows, Intel Mac, other-host or other-version support.
- **A-004 — Confirmed media workflow**: On 2026-11-30 the user specified Ableton-style
  reference-in-place import and explicit collection into the project. Automatic permanent
  library copies and sample embedding during ordinary saves are excluded. The user accepted
  qualified native Collect All and Save as the preferred route, with a plugin Collect Sample
  Into Project fallback sufficient for v1 when native integration cannot be qualified.
- **A-005 — Confirmed generator reuse**: On 2026-11-30 the user selected the existing
  Cobbles/Marbles generator as the musical core. Original rhythm, randomness and Deja Vu
  semantics are required; only their sample-playback interpretation is new. Fidelity is
  measured against pinned Cobbles behavior, including its documented host/safety adaptations.
- **A-006 — Planning dependencies**: Exact build/decoder versions, thread boundaries,
  fixture construction, project-reference resolution and instrumentation belong in the plan.
  They must meet these user-facing contracts and the constitution, rather than change them silently.
- **A-007 — Confirmed output mapping**: On 2026-11-30 the user selected corresponding
  X-to-lane routing with independently adjustable influence on position, pitch, length and
  reverse. The explicit mapping ranges/defaults above implement that choice.

## Out of Scope

Granular/cloud playback; live audio capture; multiple loaded samples per instance; automatic
transient detection; independent time stretching or pitch correction; source BPM/key detection;
scale learning; spectral processing; built-in filter/reverb/delay; host clip/warp-marker import;
Live Browser/clip drag-and-drop guarantees; MIDI output; MPE; external modulation routing; assignable modulation matrices; Y-to-audio modulation;
separate lane audio buses; plugin-side audio export; automatic deletion of source or collected samples;
other operating systems, CPU architectures or plugin formats; exact Marbles hardware emulation.
These exclusions do not limit Live's ordinary ability to record or render the plugin's audio.

### Beat trigger scheduling — approved 2026-12-01

Each lane independently selects Rhythm, Beat or Random under global Host triggering.
Beat starts on the next selected interval boundary from PPQ zero; Random starts at
the next 1/8-beat boundary, then accumulates independent gaps. An exact starting
boundary is eligible. Musical events retain the existing reported bridge latency.
Changing a Beat interval rejoins its new grid; mode changes discard pending events
for that lane. Tempo changes preserve musical positions. Seeks/loop wraps re-anchor
without catch-up bursts. Stopped, bypassed, Panic-suspended or invalid timing produces
no new voices. At extreme tempos, at most one event per lane/sample is admitted.

The core and X Clock continue unchanged, and each delivered voice reads current X.
Muted or capacity-exhausted lanes still advance their scheduler. Each random stream
is separate from Marbles. Repeatable restores captured/initial random baselines;
Fresh retains evolving streams. Capture, Reset, New Pattern and state restoration
carry the scheduler state. Audition and the separately specified MIDI path remain separate.

## Factory and User presets (T101)

The header offers twelve factory sounds and a User submenu. A factory selection keeps
the musician's source and region and replaces interior cuts. Only an empty slot or
an active demo follows the assigned built-in audio. Import over a demo carries the
edited controls and requested slice count onto the entire new source. Missing or
changed media remains recoverable. See [preset behavior](contracts/presets.md).
