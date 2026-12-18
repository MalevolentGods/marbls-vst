# State, Ownership and Thread Contract — v1

Requirements: FR-003/004/010–013/016–018/020–023/026; SR-001–006/009/010.
Definitions and fields are in [data-model.md](../data-model.md).

## Execution and ownership

| Context | Owns and may do | Must not do |
|---------|-----------------|-------------|
| VST3 process/audio | Mutable core and bridge, automation cursors, 24 voices, ramps, fixed mailboxes, atomic safety/status words | File/network/UI calls, decoding, heap allocate/free, locks/waits, unbounded enumeration, object destruction that releases storage |
| Coordinator, serialized off audio | Desired patch revisions, accepted command journal, media requests, state validation, view/controller messages | Read live mutable DSP objects or publish partially validated state |
| Worker, one per instance | Probe/decode/hash/analysis, collection/preset I/O, immutable assets, retirement/reclamation | Access mutable engine/voices or depend on editor lifetime |
| UI/main | JUCE Component/NSView, gestures, chooser/drop actions, 30 Hz telemetry polling | Decode or block on a job; directly mutate engine/sample storage |
| Non-processing lifecycle (`setupProcessing`, `setActive`, state calls) | Create/preallocate structures; attach services; prepare/release configurations | Free a generation before readers quiesce; assume `setProcessing` is a non-audio callback |

Coordinator serializes otherwise multiple producers into single-producer command mailboxes.
Controller/processor connection uses an instance-local service established outside process;
no global mutable engine/RNG/media state. Disconnecting the view removes UI subscribers only.
Processor destruction cancels jobs and joins workers after audio has stopped.
`setProcessing(true/false)` may run on the processing thread: it only updates bounded
runtime/latch state and never allocates, frees, waits or joins. Preparation and reclamation
occur in non-processing lifecycle/service work after host synchronization establishes
quiescence. Do not join a worker merely because `setProcessing(false)` was called.

Use fixed slot indices plus generation counters, not callback `shared_ptr` or raw persistent
pointers. Asset slots have explicit Free -> Building -> Ready -> Active -> Retiring -> Free
ownership. Only a worker frees storage. Audio switches an already validated generation and
acknowledges retirement with a monotonic atomic epoch after the final voice/read is gone.
This acknowledgement does not depend on an enqueue succeeding. Worker-held portable-save
leases also delay reclamation; a lease never permits a third unbudgeted decoded generation.

## Bounded control and overload

Total pending event/control entries are capped at 1,024, allocated once:

| Reservation | Capacity | Full behavior |
|-------------|----------|---------------|
| Native bridge result frames | 32 | Internal invariant failure stops generation safely and reports error; never overwrite unread frames |
| Editor/state commands and accepted intent journal | 32 | Coalesce not-yet-accepted continuous edits; otherwise report Busy before accepting a new command |
| MIDI groups and host automation points | 960 shared | Reject excess new items with overload telemetry; preserve admitted item order and generator advancement |

Safety stop/bypass/Panic/reset requests use separate fixed atomic latch/revision fields,
not a queue entry. They remain observable under floods. Reset targets an immutable validated
capture generation and can supersede stale ordinary work. Host transport stop is read
before normal inputs. For the 64 known parameters inspect bounded queue headers first and
service bypass before normal points; arbitrary unknown/duplicate IDs or invalid counts
produce a bounded diagnostic. If invalid/oversized headers prevent locating safety controls
within the fixed scan bound, fail safe to silence and suspend generation until valid setup;
do not continue sounding while merely reporting the problem. Never loop over an
attacker/host-provided unbounded count.
Within the normal event pool, a deterministic timestamp/parameter-ID admission order is
used; matching partitions below capacity must yield identical decisions. Overload need
not preserve dropped automation but must not corrupt state or prevent shutdown.

Voice arrays are fixed at 8/lane, including releases. Muting a lane prevents new events
and releases its sounding events without skipping core advancement. A capacity drop does
not call RNG or reset the core. UI telemetry is lossy bounded data: replacing an old
meter/playhead value is allowed, dropping a safety command is not.

Runtime snapshot slots, waveform data, coefficient tables and diagnostics have separately
bounded byte storage within the memory budget; they are not additional unbounded command
queues. Callback work is bounded by frame count, kernel support, voices and admitted inputs.
No retries waiting for readers, CAS spin loops, or retry-until-success snapshot copying
are allowed in process. Single-attempt publication can retain a previous telemetry snapshot;
the authoritative state handoff uses reserved slot ownership, not a racy seqlock over mutable
non-atomic memory.
Before accepting a command, reserve both a slot and its worst-case serialized bytes.
Fold completed Load/Reset targets into one desired-state mirror rather than retaining
multiple full patch copies in the journal. Keep compact ordered scalar/action intents,
and reject an unrepresentable command before acceptance. The current patch plus accepted
intent must always fit the 1 MiB save limit; immediate getState may not fail because an
already-accepted journal grew beyond that cap.

## State envelope and model schema

Host chunk: magic `MMUCSTA1`, schema version, payload byte count <=1 MiB, checksum and an
explicit little-endian field archive. Use fixed-width integers; serialize float bit patterns
with validated finite/range checks. No C++ structure dumps, pointers, padding, function
addresses or serialized allocator state. Paths are length-bounded UTF-8; manifest sizes
and field arrays are validated before allocation. Only the current envelope version 3
is supported; model/engine schema remains 1. Earlier and unknown versions fail without
mutating the prior patch. The user confirmed on 2026-12-01 that this greenfield application
does not require backwards compatibility or migration of development state.

Persist:

- Plugin/control/DSP identity versions and completed/accepted revision counters.
- Current parameter values, slice map/region, media reference and both identities.
- Full working engine archive, initial restart archive and optional captured baseline;
  all t/X/Y state, memory histories, RNG state and immutable factory scale identity.
- Clock bridge continuation: native tick/sample/phase counters, partial input group,
  previous gates, delayed control frames, last valid host context and automation endpoints.
- Per-instance New Pattern seed-generator state/action ordinal; any accepted action intent
  not yet applied, expressed as values/revisions rather than pointers.
- Captured patch controls/mappings/region/slices/sample identity and its generator baseline.

Exclude source audio, decoder jobs, temporary file paths, half-dragged editor gestures,
meter values, sounding voices and queued external MIDI notes. Delayed *control frames*
needed to continue the saved engine are distinct from transient sounding events. A saved
mid-block continuation is retained as working state; host start/seek still follows the
declared restart semantics and rebases the bridge without replaying skipped time.

The original core archive capacity is 32,768 bytes. Validate both its field bounds and
engine version. Because the reused `restore()` mutates on failure, restore into a staging
engine, never the active engine. Only a wholly validated patch/engine/reference transaction
may publish. Application during processing copies bounded prevalidated state into already
constructed runtime storage; it does not allocate or parse variable data there.

## Working, captured and restart state

An initial seed is obtained off audio once per instance; it initializes a private seed
sequence whose state is persisted. New Pattern advances that private sequence and records
the exact chosen seed in its command. No wall-clock/system random calls occur in process.
Mapping and playback never draw from another RNG.

Capture requests are revisioned. While processing, capture the next complete native
five-frame boundary and its coherent patch; keep the UI Pending until acknowledgement.
While stopped, capture the last complete state immediately using the coordinator's mirror.
While bypass or Panic suspends generation with transport running, the processing boundary
completes Capture from the latest complete engine state rather than waiting for a clock
that cannot advance. Later accepted edits retain revision order, including unbypass.
It does not change Rhythm/X Memory or copy prior audio. Reset is disabled without a capture.
Reset restores the captured patch and engine together, releases voices and discards stale
scheduled events. New Pattern reseeds only working exploration; it never overwrites an
existing capture. With no capture it also establishes the initial restart baseline.

Host start/seek/loop in Repeatable restores only the captured/initial engine restart state,
retains current controls, clears transient event queues and primes host phase at the
destination. Fresh retains evolving state. This differs deliberately from Reset, which
restores the entire captured patch. Sample replacement invalidates capture; matching relink
and collection preserve it because playable identity is unchanged.

## Coherent save without waiting for audio

Publish field-wise snapshots at complete native boundaries into owned fixed slots,
including revision and bridge phase. Bound their cost and include it in SR-009 timing.
The coordinator consumes these snapshots and maintains an independent validated mirror.
It never reads fields that audio is changing. A save serializes the newest coherent
snapshot and the accepted command journal newer than its acknowledged revision.

Load/Reset/New Pattern changes already accepted but awaiting a callback are represented
by their validated target values, so immediate save cannot revert to an older snapshot.
For Capture accepted while running but still awaiting its next boundary, persist the
pending capture intent alongside the old captured baseline and completed working snapshot;
on restoration apply that intent at the next complete boundary, or immediately from the
latest completed state if stopped. It is an accepted command, not a half-finished gesture.
Show Pending until the capture actually completes. Never claim future, unprocessed audio
has already been captured.

Drain/replay accepted state-changing intent into an off-audio mirror when the host is
inactive; do not synthesize musical clock advances. Revision acknowledgements retire
commands exactly once. A stale audio snapshot cannot replace a newer accepted restore.
Tests must exercise save immediately after restore/reset/reseed/capture, stopped callbacks,
concurrent import completion, repeated getState, and stale mailbox publication.

### Current-reference length encoding

The implementation records `MediaReference.referencedBytes` separately from original
source provenance. A nonzero known length is encoded after the current envelope's base field
archive as the four literal bytes `RFL1` followed by an unsigned little-endian 64-bit
length. This 12-byte extension is included in the existing payload length/checksum and
1 MiB limit. An absent extension means unknown length; new imports and relinks record
the observed complete-file length. Explicit
zero, lengths above 2 GiB, unknown tags, duplicate extensions and other trailing bytes
are rejected. Both forms belong to the current envelope; older envelope versions are
unsupported.

## Transactional load and missing media

Parse/validate checksum, schema, complete patch, slice bounds, engine archives and media
identity off audio. Reject damaged/unsupported state without altering active audio or
controls. A valid patch referring to missing media is different: it becomes the saved
silent Missing Sample patch, not the old unrelated audio with new controls.

Host `setState` is the non-audio readiness barrier: validate and prepare the referenced media
fully before returning a successful playable restoration. It may execute the bounded worker
job synchronously or wait for that job outside processing, with the maximum-file 30-second
budget and a failure result on timeout/reservation failure. It never waits for a future audio
callback to complete readiness. Retain the previous state on such failure; a genuinely missing
or changed reference instead installs the valid silent recovery patch described above.

At success, a prepared complete generation is ready to install before the first output
frame, even if the host immediately calls `setActive`, `setProcessing` and offline `process`.
Test that sequence and state restore while already active; no silent opening frames are
accepted as successful recall. Use existing quiescence/retirement acknowledgements or reject
a reservation that cannot complete within budget; never allocate a third full sample or
wait on processing that the host has stopped. Non-audio host restore can take time during
Set loading; it is distinct from the interactive import service. Interactive Import/Relink/
Portable Load remain asynchronous and cancellable with responsive UI; only a complete
validated target is accepted for handoff. No decoder runs in `process` or `setProcessing`.

Filesystem publication, collection and portable format are defined in
[import-media.md](import-media.md). The host owns persistence of its own state chunk;
plugin-owned writes use explicit destinations and recoverable publication. This plan does
not claim to make Live's filesystem writes atomic.

## Verification obligations

Use ASan/UBSan for malformed data/bounds and a separate TSan build for jobs/mailboxes;
stress cancellation, latest-request wins, stale snapshots, generation ABA and editor closure.
Use an allocation/lock/I/O guard around the actual VST3 processing entry in the harness;
audit SDK/framework calls beyond project DSP. Native callback timing includes state
publication, parameter merging, output conversion and diagnostics. Instrumentation records
fixed counters/histograms and drains off audio; it must not print/log/allocate in process.
No exception escapes SDK entry points; unexpected runtime faults produce bounded silence
and a latched error, with cleanup outside audio.

### Lane polyphony fields

The three polyphony descriptors follow the original 55; existing indices and IDs
are unchanged. Their values and endpoints are serialized in every current parameter
set, including captured and replay state. Prior development envelopes 1 and 2 are
retained only as rejection fixtures, with no migration path.

### State envelope version 3: beat scheduling

Writers emit version 3 with 64 parameter values/endpoints; readers accept only that
version. New patches default to Rhythm and 1 beat; normalized endpoints use each
descriptor's default (0 and .6).

WorkingPattern adds current BeatState and initial BeatSeeds; CapturedPattern adds
BeatSeeds for restart. BeatState stores three RNG states, three lane schedules
(next PPQ, interval, mode, armed), latest X values, a 32-byte pending lane-mask ring,
ring head, expected next PPQ and running flag. Field encoding is explicit, bounded
and validated. Replay prefixes include complete working continuation; replayed New
Pattern derives new independent seeds from its recorded seed. Reset restores the
captured RNG baseline and clears transient timing. RFL1 and engine/model schema 1
remain unchanged. Older builds reject the new envelope.
