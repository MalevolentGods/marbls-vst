# Data Model — Generative Sample Manipulation

Schema 1; related contracts: [playback](contracts/playback-host.md),
[import/media](contracts/import-media.md), [state/ownership](contracts/state-ownership.md).
These are planned value models, not database tables or an external network API.

## SampleIdentity and MediaReference

`SampleIdentity`: identity schema, SHA-256 of canonical playable audio, source rate,
playable channel count (1 or 2), frame count, canonical layout (mono or ordered L/R). Canonical hashing
uses normalized float64 values, independent of retained int32/float32 storage tag.

`SourceProvenance`: original file SHA-256/byte count, original container/codec/bit depth,
original channels/selected channels, decoder identity and OS build, priming/remainder,
raw and valid frame ranges, sanitized-value count. It does not grant ownership of a source.

`MediaReference` is a tagged union:

| Kind | Fields | Resolution |
|------|--------|------------|
| ExternalFile | Absolute location hint, expected file and playable identities | Validate bytes/content; missing/changed requires visible recovery |
| ProjectRelative | Verified root hint, safe relative path, collected-file identity, original provenance | Resolve under selected/verified project root; folder relink if moved |
| PortablePayload | Portable file location/hash, checked payload offset/length, typed PCM descriptor | Verify container and payload; no permanent extraction on load |

Every reference links one SampleIdentity and has its own current file/payload byte hash,
separate from the retained original-source hash. Multichannel extraction indices never alter
the canonical playable layout hash. Paths alone never identify sound. Collection and
relink update the reference/provenance without invalidating a matching sample's capture.

## SampleAsset and ImportRequest

`SampleAsset`: immutable generation ID, SampleIdentity, SourceProvenance, storage tag,
owned planar int32/float32 buffers, source frames/rate/channels, bounded waveform min/max
levels and warnings. No user source file is writable through this entity.

Validation: positive frames/rate; codec-valid source rate <=192 kHz; duration <=300 seconds;
playable buffer <=512 MiB; checked multiplication/offset arithmetic; finite canonical values.
Each lane and voice refers to a generation handle. At most two decoded assets exist during
replacement/retirement, including worker leases; disposal is outside audio.

`ImportRequest`: monotonically increasing ID, operation (Import/Replace/Relink/StateResolve),
read-only source descriptor, expected identity for relink, cancellation generation, status,
descriptor-reported logical file length, validated read extent, progress, reservation bytes
and actionable error. Reject length >2 GiB (2,147,483,648 bytes) before full hashing/decode,
bound reads and reject source mutation. Request-to-Ready timing includes all preparation
and queue/retirement waits under SR-008. Status flow:

```text
Requested -> Probing -> Decoding -> Validating -> Ready -> Published
     \          \           \          \          \
      +----------+-----------+----------+-----------+-> Cancelled / Failed / Superseded
```

Only the newest uncancelled ID publishes. A request can wait for retirement/budget without
allocating a third asset. A failed import preserves active state; a valid missing-media
state load intentionally changes to a silent saved patch.

## Region and SliceMap

`Region`: sample identity plus half-open frame interval `[start,end)`.
`SliceMap`: requested count 1–64, effective count `min(requested,end-start)`, sorted boundary
array of effectiveCount+1 source-frame positions and revision.

Invariants: `0 <= start < end <= sample.frames`; first/last boundaries equal region ends;
strictly increasing boundaries; every slice has at least one frame. Equal slicing uses
`boundary[i]=start+floor(i*(end-start)/effectiveCount)` with checked wide arithmetic.
Interior drag clamps between neighboring boundaries plus/minus one frame. Region changes
rebuild equal slices; boundary edits preserve the rest. Persist this source-rate geometry,
not normalized UI pixels. Sounding events retain their original local bounds.

## PlaybackLane, MappedEvent and Voice

Three `PlaybackLane` values have fixed lane IDs 1–3 and X source indices 0–2. Fields:
enabled, levelDb, pan, position, positionAmount, transpose, pitchAmount, length,
lengthAmount, direction, reverseAmount. Ranges/defaults are exactly those in the spec.
The generator parameters are shared; lane mapping amounts never modify raw X outputs.

`MappedEvent`: logical/due host sample positions, lane, source generation, slice index,
sampled v/u, source extent, semitones, direction, velocity, fade values and sequence ordinal.
Mapping is pure and deterministic. No extra RNG fields exist.

`Voice`: free/playing/releasing status, copied MappedEvent, positive double read step,
fixed output-frame count `ceil(sourceExtent / step)`, current output-frame index and
envelope position. Evaluate the zero-extended forward/reverse virtual source sequence
at local distance `outputFrameIndex * step`; direction changes the source-index mapping,
not the event duration. Level/pan/output smoothing is
runtime state shared by the corresponding controls. Exactly 8 slots per lane, 24 total;
release and audition occupy ordinary slots. Voice lifetime ends when its output-frame
count is consumed or a defined safety transition ends it. A one-output-frame event is
silent; a one-source-frame slice may occupy multiple output frames. Voices are not serialized.

## GeneratorState, ClockBridgeState and WorkingPattern

`GeneratorState`: versioned bounded 32,768-byte field archive of the pinned core, including
owned RNG, t/X/Y state, histories, quantizers, phase/ramp state and gate alignment tails.
Factory-scale identity and hidden defaults are explicit. No entropy-buffer writes are
allowed without extending the archive and its tests.

`ClockBridgeState`: integer native tick and host sample counters; partial five-frame input;
PPQ/tempo/context validity; previous gates; 32 delayed result-frame slots; fixed latency;
automation endpoints/cursors; next scheduling ordinal. External MIDI request groups use
the shared bounded event pool and are transient, not persisted incoming notes.

`WorkingPattern`: GeneratorState, bridge continuation, current control values, private
seed-sequence state, latest seed, completed revision and initial restart archive. It
evolves only through accepted clock/input/control actions. Instance-owned state has no
global mutable sharing.

## CapturedPattern and PatchState

`CapturedPattern` is optional and contains sample identity, region, slice map, all musical
controls/mappings, generator restart snapshot, factory-scale identity, seed state and
capture revision. Capture replaces it; ordinary exploration/New Pattern does not.
Reset restores its full patch. Host Repeatable restart uses its engine baseline while
retaining current controls. Intentional sample replacement clears it.

`PatchState`: schema and algorithm versions, MediaReference, SampleIdentity, region/slices,
three lanes, global/generator parameters, WorkingPattern, optional CapturedPattern,
initial restart state and accepted/completed revision metadata. Host-save payload <=1 MiB;
no audio, decoder jobs or sounding voices. A portable preset embeds this state plus typed
PCM, rewriting its media source to the portable payload at load.

Validation is all-or-nothing: enum/range/finite checks, slice/media consistency, bounded
lengths, core archive validation on a staging engine, checksum/version validation and
legal references. Failure never partially mutates the active patch.

## Command, Snapshot and MediaTransaction

`Command`: revision, type, validated scalar/value arguments or immutable target handle,
target media generation and action seed where applicable. Types include SetRegion,
SetSlices, Capture, Reset, NewPattern, Audition, ReplaceAsset and InstallPatch. Capacity 32.
Accepted commands survive immediate save through an intent journal; half-dragged UI
gestures and in-flight imports do not. Safety latches bypass ordinary command capacity.

`CompletedSnapshot`: slot ownership/epoch, completed revision, coherent PatchState view
and bridge continuation. Fixed buffers have one writer and an explicit reader lifetime;
audio never spins until a reader releases a slot. The coordinator mirror plus journal
resolves immediate save after state-changing actions without waiting for another callback.

`MediaTransaction`: ID, source identity, explicit destination, temporary-file ownership,
publication phase, expected destination identity for authorized overwrite, verified file
hash and prospective reference. States are Prepared -> Writing -> Verified -> Published
-> ReferenceCommitted, with Cancelled/Failed from any safe boundary. Failure before reference
commit keeps the old reference; a published orphan is not automatically deleted.

## QualificationRecord

Fields: requirement/scenario IDs, category (automated/native/listening/release), status,
plugin source/build hash, dependency manifest hash, machine/OS/Live/device/driver/rate/buffer,
fixture hashes, command/procedure, start/duration, metrics/thresholds, listener where
applicable, evidence path and limitations. Status is one of PASS/FAIL/PENDING/BLOCKED or
justified NOT APPLICABLE. A document/design PASS is never a runtime QualificationRecord PASS.
