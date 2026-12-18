# Import, Media and Portable Files — v1

Requirements: FR-002–006, FR-016–018, FR-020, FR-023–024, FR-026;
SR-001/003/007/008; SC-001–003/006/011. The exact target is native arm64
Live 12.2.7 on macOS 26.6.2 build 25G83. Every row below is required; all runtime
coverage is currently PENDING. A prototype subset must list its missing rows.

## Decoder and fixture matrix

Probing uses bytes/container metadata, not extension alone. The selected extension is a
hint for the chooser only. Use the pinned versions in [dependency pins](../../../docs/DEVELOPMENT.md).

| Family | Required attributes | Runtime route | Required reference cases |
|--------|---------------------|---------------|--------------------------|
| FMT-WAV | PCM little-endian mono/stereo 8/16/24/32 integer, 32 float | Strict RIFF/WAVE parser + JUCE raw PCM reader | Integer extrema/low bits, float values, uneven chunks, silence, short file, >2 channels reject |
| FMT-AIFF | AIFF/AIFF-C integer 8/16/24 in allowed endian variants; float32 big-endian | Strict FORM/COMM/SSND validation + JUCE PCM reader, including signed 8-bit PCM | Real NONE/twos/sowt/fl32 fixtures and signed-8 material, `.aifc` and `.snd` aliases, endian/channel impulses |
| FMT-FLAC | Native FLAC 8/16/24 integer; mono/stereo; multichannel front L/R only | Direct strict libFLAC adapter | Stereo and 3–8 channel layouts, visible front-pair notice, CRC/MD5/frame-count errors |
| FMT-OGG | Ogg Vorbis mono/stereo | Strict libogg/libvorbis adapter | Valid end granule, packet/page CRC, chained same-format streams; incompatible chained attributes rejected explicitly |
| FMT-MP3 | MPEG-1/2 Layer III, mono/stereo, CBR/VBR | AudioToolbox source-rate decode + MP3 frame/gapless validation | Xing/LAME padding, VBR, no metadata, actual MP3 named `.wav`, MP3 in RIFF wrapper where recognized |
| FMT-M4A | M4A/MP4 AAC or ALAC, codec-valid mono/stereo | AVFoundation single-audio-track/protection preflight; AudioToolbox source-rate decode | AAC/ALAC, edit/priming tables, optional video track ignored, zero/multiple audio tracks reject |
| FMT-AAC | Standalone unprotected ADTS AAC, mono/stereo | Strict ADTS framing + AudioToolbox | Separate convenience-extension fixtures, priming convention, malformed headers |

For every family cover 44.1/48/96/192 kHz where valid, plus legal lower-rate cases;
do not manufacture invalid MP3 attributes to fill the table. A manifest records codec-valid
combinations and justified not-applicable combinations. Include every supported bit depth
and channel interpretation. Test accepted formats against the named Live version as well
as the plugin. Plugin alias and standalone-AAC conveniences are identified separately.

Reject Ogg FLAC, Opus, split-stereo import requests, non-FLAC multichannel audio, protected
media and excluded compressed PCM variants with an actionable reason. A single ordinary
mono file is still valid; do not reject it merely because its name resembles half of a
split pair. Multiple Finder files are rejected with “Choose one audio file.” An MP4 with
one permitted audio track imports only that track; no video decoding or playback occurs.

The preflight and streaming adapters must expose malformed/truncated decode errors rather
than silently pad a damaged recording with zeros. Validate container lengths using checked
64-bit arithmetic; verify actual decoded frame count, FLAC error callbacks/MD5 when present,
Ogg CRC/final granule, and end markers for formats that define them. MP3/ADTS AAC instead
require complete final frames and clean EOF, checking declared counts when present; they do
not require an invented end marker. Missing optional MD5/gapless/count metadata is not itself
corruption. Genuinely silent PCM is valid. Decode errors never become “silent sample.”

## Precision, gapless rules and identity

Integer PCM is stored as left-aligned signed int32; normalize as `double(x)/2147483648`.
Preserve low bits before render conversion. Float32 input and lossy output retain float32
samples. ALAC requests an integer client format to preserve its integer precision. Source
rate and channel interpretation are retained; do not resample for storage. FLAC down-selection
decodes multichannel chunks but stores only front L/R, never an entire multichannel buffer.

Non-finite source values become zero with a warning count. Finite floating values outside
[-1,1] remain valid source values; the output stage provides the ceiling. Canonicalize -0
to +0 for identity. `audioIdentityV1` is SHA-256 over domain marker, integer source rate,
playable channel count, frame count, canonical layout (mono or ordered L/R) and finite float64
samples in interleaved frame/channel order. Hash incrementally; no extra full sample copy.
Different storage tags can match if these exact playable values and header agree.

Store current referenced-file SHA-256/byte length separately from original-source provenance.
Provenance holds the original hash, decoder/OS identity, original channels and selected indices,
sanitization count and gapless diagnostics. File-byte identity detects
edits even when a path is unchanged; playable identity supports deliberate relink to an
exactly equal representation. Normal reopen does not silently accept changed bytes merely
because the decoded identity happens to match: offer content-checked Relink explicitly.

Track raw decoded frame count, valid frame range, priming and remainder. Apply container
edit lists, packet-table and Xing/LAME metadata exactly once; distinguish a decoder that
already trims. If metadata is absent, retain all decoded frames and record that convention.
Runtime identity includes only retained playable frames. Fixtures compare against an
independent FFmpeg decoder using declared fixed alignment; no best-fit alignment search
may hide a delay bug. Lossless tolerance is one source quantization step or 1e-6 for float;
lossy normalized RMS error <=0.001 and aligned duration within one decoded frame. Define
normalized RMS as `rms(actual-reference)/max(rms(reference),1e-12)`; an all-zero reference
instead requires absolute RMS error <=1e-6. Identity matching itself has zero tolerance.

## Import transaction and resource bounds

1. Coordinator assigns a monotonically increasing request ID and acknowledges loading.
   Accepted work belongs to the processor instance, not the editor.
2. Worker opens a stable read-only descriptor and checks its logical file length
   <=2 GiB (2,147,483,648 bytes) before full hashing or decoding. The limit counts every
   container byte, including metadata, padding and non-audio tracks, not allocated disk
   blocks. Bound reads to the validated file extent, reject source growth or other mutation,
   then probe, reserve budget, decode in bounded chunks, sanitize/hash and build a bounded
   waveform hierarchy. Cancellation is
   checked between chunks and during analysis. The UI acknowledges cancel within 100 ms;
   worker cleanup can finish later without publishing a cancelled result.
3. Enforce source-file bytes <=2 GiB, duration <=300 seconds and playable bytes <=512 MiB,
   rejecting any exceeded limit without truncation or replacement of the previous patch.
   Check declared and actual sizes, overflow, zero frames, and allocation failure. Track
   codec scratch, file buffers, waveform and all owned storage in the instance budget.
4. Only the latest still-valid request can publish. Generation validation occurs again
   immediately before handoff, so an older decoder completion cannot win a race.
5. An accepted replacement atomically installs asset/identity/new region/slices/capture
   invalidation together. Existing old-generation events release <=50 ms. Retire the old
   sample only after audio reports no references; free it on the worker.

Keep at most two decoded generations. While an old generation retires, acknowledge a new
request but wait/cancel on the worker before allocating the next full buffer. Import/cancel
failure retains the previous playable patch and reference. In-flight import is not saved.
If source bytes change during decode/copy, fail the transaction rather than combine versions;
use a held descriptor plus before/after metadata and verified streaming hashes.

SR-008 measures from request acceptance through playable readiness publication on the
reference SSD, including queue/retirement waits, probing, complete-file hashing, decoding,
validation and waveform preparation. The normal 30-second stereo 48 kHz PCM fixture must
be Ready within 2 seconds; the maximum supported file, including large container overhead
within the 2 GiB limit, within 30 seconds. A timeout preserves the previous patch and
reports failure; a timed-out supported fixture fails performance acceptance. Progress
and cancellation remain available throughout preparation.

Budget reservations are 512 MiB/sample, <=128 MiB working decode scratch, <=16 MiB waveform
data, <=16 MiB filter/snapshot/runtime structures, and <=96 MiB remaining instance services/
UI accounting in steady state. The allocator enforces the overall 768 MiB/1.5 GiB caps even
if a component estimate is exceeded. Attribute global immutable tables conservatively to
each instance. OS/host allocator overhead is additionally measured at process level and
reported; it is not hidden by summing only playback buffers. Reservation failure rejects
the new work and leaves playback intact. Persistent storage is only created on explicit save
or collection; bounded temporary scratch is owned, cancellable and not a backup promise.

## External references and recovery

Normal import/save retains `ExternalFile` location, both identities and the full patch;
no permanent copy and no audio in the host state chunk. A loaded sample keeps playing if
its pathname disappears. On reopen, missing or changed media produces the saved patch in
Missing Sample/Changed Sample status, with silence and a Relink/Replace action.

Relink decodes/checks content identity and preserves region, slices and capture. Exact
playable matches in another lossless representation may be accepted by this explicit
action. Incorrect audio is rejected with an offer to use the separate Replace Sample
workflow. Replacement resets source-dependent edit/capture state only after success.

Decoder-version changes must be recorded and requalified. Never silently rewrite saved
identity using a looser tolerance. A portable canonical payload avoids dependency on
the original lossy decoder for its future audio representation.

## Collect Sample Into Project

The v1 baseline is the accepted plugin fallback; native Collect All and Save is unqualified.
The user selects a Live Project root explicitly, including for an unsaved Set. No inferred
parent of the plugin bundle, current directory or preset path is accepted as a project root.

1. Resolve the selected root and create only the owned `Samples/MARBLS/` subdirectory.
   Use relative path components and no-follow/containment checks for new writes. Existing
   directories that redirect outside the selected root are rejected, not followed silently.
2. Prefer an exact copy of the still-matching original source. If the source is unavailable,
   changed since import, or is a portable payload, materialize the currently loaded typed
   PCM as verified WAV (int32 or float32, same rate/channels/frames). If no playable memory
   exists, require successful relink first. Never copy changed source bytes as the old sound.
3. Stream to an exclusively created operation-owned temporary sibling; hash/verify content,
   flush using `F_FULLFSYNC` where supported, and publish with no-replace semantics.
   Name media using audio identity plus suitable extension; reuse an existing file only
   after identity verification. Different content at a proposed name receives a suffix.
4. Publish the new project-relative reference only after verified file publication.
   Store project-root hint, relative path, playable identity and the new referenced file hash;
   preserve the original source hash separately as provenance.
   Display “Collected. Save the Live Set to retain this reference.”

Cancellation/disk-full/failure retains the old reference and sample. A file successfully
published before a crash but not referenced may remain; v1 does not automatically delete
potentially referenced media. Moving a whole project first tries a previously verified
root hint; if absent/wrong, Select Project Folder resolves the saved relative path and
verifies identity. Do not scan the user's disk or choose a same-name file silently.

Collection affects this instance only. A save/reopen must persist the new reference before
relocation acceptance. Ten isolated collect/save/reopen/move trials with original media
unavailable are required. Native collection integration can be investigated separately;
success of the fallback does not establish native-command support.

For existing validation Sets, retain read access to the exact saved
`Samples/MalevolentMucs/` reference under the same containment and identity
rules. Never redirect a missing file to another folder. New collection always
uses `Samples/MARBLS/`.

## Portable preset format

Save new files as `.marbls`. Accept `.mmucs` in the load chooser as well.
Both extensions use the same versioned binary format.

One `.marbls` file contains: 8-byte magic `MMUCPRE1`, little-endian container/schema version,
checked 64-bit manifest/payload lengths, SHA-256 of manifest and payload, a state manifest
(<=1 MiB), and one typed PCM payload (<=512 MiB). Payload is planar int32 or float32 in
little-endian order with rate/channel/frame metadata. No paths or multiple archive entries
are interpreted as extraction destinations. Patch validation and hashes must finish before
any active state changes. No compression avoids expansion bombs and extra dependencies.

Save explicitly captures a coherent state revision and leases the matching immutable
asset on the worker. If a replacement would need a third sample buffer while that lease
is held, defer it with a status; never exceed the memory cap. Preserve the sample identity
and both working/captured state. Loading records portable file/payload byte hashes as the current reference while retaining
original-source provenance. It treats the portable file and payload range as the media source; decode into transient memory without creating a library.

The version-1 header is 92 bytes: magic at offset 0, uint32 version at 8, uint64
manifest length at 12, uint64 payload length at 20, manifest SHA-256 at 28 and payload
SHA-256 at 60. Numeric fields use little-endian encoding. The bounded manifest is a
complete state chunk, including its state header; the payload immediately follows it
and contains planar typed PCM. The manifest supplies rate, layout, frame count and
storage type; the exact payload length must equal frames × channels × 4. No trailing
bytes are accepted.

To avoid a self-referential whole-file hash, the manifest uses a `PortablePayload`
reference whose location is the literal `/MMUCS_PORTABLE_SELF`, root hint is empty,
referenced-file digest and length are zero, and payload offset/length identify this
container's own payload. That marker is never opened as a filesystem path. Load verifies
both section hashes and canonical playable identity, then binds the reference to the
actual selected file's complete hash, size and path. Subsequent ordinary host saves
record that concrete reference. Saving a portable preset alone leaves the active
instance reference unchanged.
An overwrite destination matching the original source bytes or the current media
file is refused even with confirmation; choose a different preset file. This protects
source audio and prevents a save from making the unchanged host reference stale.

Publication uses exclusive temporary creation in the destination directory, full validation,
flush, atomic no-replace publication, and parent-directory synchronization where supported.
An existing preset is never replaced without explicit overwrite confirmation. For an
authorized overwrite, atomically replace only the verified, still-matching destination
identity observed at confirmation; a concurrent destination change fails safely. A backup/
exchange strategy must preserve the previous valid file through interruption until the
new publication is durable. Report durability errors; do not report success prematurely.
Delete only temporary/backup files provably owned by that operation, never source media.

Inject failures at creation, partial write, flush, verification, publication and reference
update. On load failure preserve the entire preceding active patch. Ordinary host-state
save remains reference-only even when the reference points to a portable preset.
