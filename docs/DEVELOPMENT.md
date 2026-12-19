# Development

This repository contains the sample instrument, pinned inputs, fixture tooling,
reference/SDK/render tests and native qualification procedures. See the
[product specification](../specs/001-generative-sample-manipulation/spec.md) for acceptance criteria.
The SDK self-test fixture and actual MARBLS integration targets are separate.

See [Windows builds and release qualification](WINDOWS.md) for the separate
Windows 11 x64 target, tag workflow and Zeus procedure.

## Pinned build

Use native arm64 macOS, CMake 3.27.6, GNU Make 3.81, Apple clang 21.0.0 build
`clang-2100.1.1.101`, SDK 26.5 build 25F70, deployment target 26.0 and C++20.
`CMakePresets.json` selects `/Library/Developer/CommandLineTools` through a
process-local `DEVELOPER_DIR`. It does not change `xcode-select` system-wide.
The subsequently installed Xcode 27.2 uses a different compiler build/SDK and
does not silently replace these pins. A pin mismatch fails configuration.

The [tag workflow](WINDOWS.md#release-from-a-tag) selects Xcode 26.5 on
the hosted macOS 26 arm64 runner. It configures Release explicitly because
the local preset selects standalone Command Line Tools. The same compiler,
SDK, Make and CMake checks apply. CI runs release tooling, replay, state,
transfer, collected M4A, recovery editor and bundle smoke tests using tracked inputs. It
extracts the ZIP, checks the signature and loads the packaged VST3 again.
Full local qualification with generated fixtures and Live remains separate.

All runtime dependencies are vendored with per-file hashes in
[source-manifest.json](source-manifest.json). Configuration verifies the complete
inventory. There are no network downloads during configure/build/runtime.
`cmake/Vst3Sdk.cmake` compiles unchanged, explicitly listed SDK sources with the
pinned Command Line Tools; it avoids the SDK top-level project's full-Xcode probe.
JUCE supplies UI/codec utilities, with no JUCE VST3 wrapper, Opus or networking.
Product core/reference targets retain `-fno-fast-math -ffp-contract=off`.

```sh
python3 scripts/verify-pins.py --routine
python3 scripts/validate-plan.py
cmake --preset dev
cmake --build --preset dev
ctest --preset dev --output-on-failure
cmake --preset asan
cmake --build --preset asan
ctest --preset asan --output-on-failure
cmake --preset tsan
cmake --build --preset tsan
ctest --preset tsan -L concurrency --output-on-failure
cmake --preset release
cmake --build --preset release
ctest --preset release --output-on-failure
```

ASan/UBSan and TSan are separate builds. None is performance evidence. Current
self-check labels include `infrastructure`, `concurrency` and `vst3`. Behavioral
labels include `reference`, `import`, `recovery`, `render` and `realtime`.
Selecting an empty label fails; do not report an empty selection as a pass.
Builds ad-hoc sign the local bundle; they do not install or publish it.
Use the explicit `make install` target for a user-folder copy.
`python3 scripts/build-sdk-validator.py` builds and self-tests the unchanged pinned
validator using verified Release SDK libraries and the same compiler/SDK. Its generated
project and command/source/binary manifest remain under `build/validator*`; vendored
sources are not edited. Candidate bundle acceptance remains a separate T089 step.

## Makefile commands

Run `make help` for the complete command list. The Makefile delegates to the pinned
CMake presets; it is compatible with macOS GNU Make 3.81. Examples:

```sh
make build                         # Configure and build Debug
make plugin PRESET=release          # Build the VST3 bundle
make install PRESET=release         # Build and install in the user VST3 folder
make test TEST=state_coordinator    # Build, then select tests by regex
make test-tsan LABEL=concurrency    # Separate ThreadSanitizer build
make test-offline LABEL=recovery    # macOS network-denied test execution
make check                         # Routine pins, specification and coefficient checks
make qualify-portable EVIDENCE=build/evidence/portable-new
make qualify-import SOURCE="/path/to/audio.wav" EXPECTED=accept DEADLINE=30
make clean PRESET=dev               # CMake clean; retain fixtures and evidence
```

`PRESET` defaults to `dev`; `JOBS=8` controls build parallelism. `TARGET` selects a
CMake build target. `TEST` and `LABEL` intersect when both are specified. `test-only`
uses existing binaries; `test-list` shows selection without running tests. Tests run
serially and propagate failures. `CMAKE`,
`CTEST`, and `PYTHON` may select executable paths. `RUNNER` is an optional shell command
prefix for tests and manual tools; quote shell metacharacters appropriately.

`qualify-capture`, `qualify-portable`, and `qualify-collection` require a new
`EVIDENCE` directory and refuse existing destinations. Import expectations are
`accept`, `reject_source_size`, or `reject_duration`; the tool prints its measured
result to stdout. `timing` runs instrumentation overhead measurement, not native
callback qualification. `generate-sinc` intentionally rewrites the checked-in table;
review its output. Provisioning and large fixture generation retain their explicit
source/toolchain recipes above. Only the explicit install target installs a candidate;
no Makefile target publishes a release.
Avoid separate concurrent Make invocations using the same build directory.

For transport/tail diagnostics, `make build TARGET=bundle_transport_probe` builds
an external SDK host that loads an existing bundle and saved state. The
[native render procedure](../tests/qualification/native-render-freeze.md#external-transport-hypothesis-probe)
documents its fixed timelines and evidence limits. CTest
`bundle_transport_probe_tooling` checks its input bounds and output preservation.
This tool does not install or modify the supplied plugin; SDK replays remain
separate from native Live transport observation.

`make install` builds `MARBLS` using `PRESET` (default `dev`), verifies its
signature, and installs `MARBLS.vst3` into
`~/Library/Audio/Plug-Ins/VST3`. Use `make install PRESET=release` for a Release
build, or override the parent directory with `INSTALL_DIR="/path/to/VST3"`.
When upgrading from MalevolentMucs, first back up the legacy bundle outside
Live’s scan folders. The installer refuses to place both names in the same folder
because they use the same class IDs. For rollback, close Live, move MARBLS
outside the scan path and restore the original bundle before rescanning.
Installation stages a complete copy before replacing an existing bundle, removes
stale files through whole-bundle replacement, and restores the old bundle if
publication fails. Close Live before replacing a loaded plugin, then reopen it
and rescan plugins if needed. Installation is not native-host qualification.

## Inputs and fixtures

`scripts/provision-inputs.py` exports exact Git objects and checksum-inventoried
archives; its help lists the required read-only source locations. It refuses
mismatching existing destinations. The source manifest retains archive URLs and
SHA-256 values. Builds do not depend on the sibling checkout once provisioned.

Fixture instructions and scope are in [tests/fixtures/README.md](../tests/fixtures/README.md).
Provision FFmpeg from the signed 9.1 source archive recorded in
[toolchain.json](../tests/fixtures/toolchain.json). Verify its signature against
the official fingerprint before extracting. Its recorded configure command
disables Apple decoders and runtime networking; LAME/Vorbis are fixture encoders.
Build first without modifications to retain the original reproducer, then apply
the tracked raw-32 ALAC patch followed by the Rice-history patch using `patch -p1` from the extracted source root,
and rebuild with `DEVELOPER_DIR=/Library/Developer/CommandLineTools make -j8`.
Record rebuilt binary hashes; the toolchain manifest must match the binaries
used for accepted reference hashes. Do not silently substitute a system FFmpeg.

Generated large/media/oracle files are ignored and consume several GiB. The
default pin verifier checks their full bytes, including sparse file extents.
`--sources-only` is for source configuration; `--metadata-only` checks recipe
coverage without claiming binary/fixture validation. Neither replaces the full
qualification command. Tests use owned storage and read-only originals.
User-owned Reflections material must never enter a source package.

## Evidence and implementation order

Follow the feature's explicit dependencies and test-before-code gates. An intended
runtime test failure must be a compiled behavioral assertion, not a missing
tool/file or compile error. Keep characterization of unchanged sources separate.
Setup checks may use infrastructure/provenance evidence instead of artificial
behavioral red/green tests.

Every task records `tests/qualification/evidence/automated/Tnnn/environment.json`
and `result.md`, with commands, dependency/fixture/source/build identities,
expected/observed results and limitations. Behavioral gates additionally retain
`red.log` and `green.log`. The build identity schema is
[evidence.schema.json](../tests/qualification/evidence.schema.json); final
candidate records additionally require plugin hashes and native setup details.
Use the Git commit and hashes of any changed inputs to identify a candidate.
The archived task ledger includes the historical suite mapping.

Keep automated, native host, callback timing, human listening and distribution
statuses distinct. Required pending/blocked/failed gates remain unchecked. A
test-only decoder patch is not a runtime import result; a source hash check is
not a source-preservation integration pass. The user is the named listener. The first-import walkthrough has user-reported
passing observations; later listening gates remain pending until observed.

The [external render-batch harness](../tests/qualification/native-render-batch.md)
prepares isolated Live 12.2.7 Sets from verified PCM and checks individual-track
exports with an independent playback oracle. Build its developer-only helper with
`make build TARGET=render_batch_state`; the CTest suite is
`native_render_batch_tooling`. Codex or an operator performs the documented native
export. Generated Sets remain experimental until the native pilot passes; tooling
tests and preparation alone never promote instrument-output evidence.

The [collection extension](../tests/qualification/native-collection-batch.md)
prepares independent T076 Trials 03–10 and verifies native collection/relocation
checkpoints. Build `collection_batch_state` and run CTest
`native_collection_batch_tooling`. It uses a separate read-only helper, leaves
the plug-in unchanged, and preserves existing Trial 01–02 evidence. Native
Collect/relink/Reset actions and listener reports remain observed acceptance gates.

## Local qualification storage

Keep active runs under the ignored `tests/qualification/evidence/` directory.
A dated archive beside the checkout preserves completed work in its original
relative layout. Historical citations refer to that archive. Keep its manifest
with it. Restore files with absolute references at their original paths or
regenerate the batch in a new directory. Never overwrite an active run.

For a fresh checkout, provision the pinned tools above and follow the
[fixture recipes](../tests/fixtures/README.md) before running `make check`,
`make build PRESET=release` and `ctest --preset release --output-on-failure`.
Normal checks cover 508 synthetic rows. Full local qualification adds the
authorized recording. Use `edge_cases.py --local-music DIRECTORY` with the
Reflections source directory, `make verify-pins` and configure with
`cmake --preset release -DMARBLS_LOCAL_MUSIC=ON` for all 509 rows.
Set this option back to OFF for routine builds.

Run historical audits explicitly from the repository root. These verify
archived results and receipt identities. They do not qualify a new build.

```sh
archive="$PWD/../MARBLS-Archive/2026-12-18"
python3 scripts/validate-plan.py --archive "$archive"
MARBLS_EVIDENCE="$archive/tests/qualification/evidence" python3 tests/support/PackageSourceTests.py
```

The packaging and native render tools accept the same evidence directory via
`MARBLS_EVIDENCE`. They default to local evidence. Use a matching candidate
and its original sources for staging. Missing or changed receipts fail verification.

Compressed fixture tests require macOS codec service access; this environment’s
sandbox returns `fmt?`. Run the actual Apple integration suite with native service
access. [Compressed import details](COMPRESSED_IMPORT.md) describe fixed alignment,
fixture corrections and the limits of this component evidence.

The checked-in sinc table is a build input. Regenerate intentionally with
`python3 scripts/generate-sinc-table.py`, then review the manifest and run
`ctest --preset dev -V -R 'sinc_reader_tests|sinc_table_reproducibility'`.
Configuration runs `--check`; it never silently rewrites coefficients.
[Sinc reader details](SINC_READER.md) record signal tests and component scope.

### Reference restoration and relink internals

Host restoration prepares a separate state generation and verified media on the worker;
the audio callback switches before output. Commands retain a unique state-owner epoch,
and reclamation runs only after audio releases the old generation. Save/restore buffers
are bounded heap allocations outside processing so host background threads can use the
default macOS stack. Native qualification is separate from these headless SDK checks.

Processor and controller loads share bounded stream validation. The controller applies
validated parameter values in `setComponentState`, so restored host controls do not depend
on opening the editor or on another audio callback. Invalid state retains existing values.
Processing reinitialization clears rate-dependent timing and voices while retaining both
the evolving engine and captured/initial restart baseline. Capture accepted during bypass
or Panic completes from the latest complete engine state on the processing boundary,
allowing later commands, including unbypass, to drain in revision order.
If generation restarts while Capture remains pending, it waits for the new clock's
first complete group instead of retaining an obsolete native-tick target.

At block completion the processor publishes the patch, bridge clock and native
working engine together. Capture freezes the restart engine at the complete
five-tick boundary. Each subsequent publication includes that restart while
Capture is present, so unread blocks can coalesce without losing the baseline.
The patch's two corresponding archive fields can be stale inside the processor.
Only the coordinator uses them for persistence, after reconstructing both from
the owned slot on an off-audio refresh. It then validates the patch and folds
the accepted journal as before. An immediate save needs no worker wake or next
callback. This adds two fixed native states per completion slot, three slots
per coordinator generation and at most two generations. See the
SDK and snapshot measurements.

Explicit relink compares the complete canonical playable identity. It changes the current
reference while retaining original provenance, captured edits and working continuation.
Active voices rebind their readers to identical typed PCM without restarting envelopes.
Reference-only intents remain folded across immediate save/reload behind pending Capture.
The optional `RFL1` state extension carries the current referenced-file length; its exact
encoding and compatibility limits are in the state ownership contract.

### Project collection internals

`ProjectCollector` runs on the bound instance worker and leases the matching immutable
asset. It snapshots the expected media identity/reference, copies a matching uncompressed
PCM source or writes a typed int32/float32 WAV for compressed or unavailable media.
Only the verified reference changes after publication.
The copy/verification buffers and reference-update patch are bounded off-audio allocations;
collection does not allocate a third decoded asset or restart the generator/voices.

On macOS, `ProjectDirectory` resolves an explicitly selected root, holds directory descriptors for
`Samples/MARBLS`, and rejects symlinks below that root. Temporary files use exclusive
creation; cleanup checks their inode identity. Publication uses `RENAME_EXCL`, exact byte
verification for reuse, and suffixed names on collisions. `F_FULLFSYNC` falls back to `fsync`
only for unsupported-operation errors. All three directory levels are synchronized before
reference commit; failures leave the old reference and retain already-published files.
A concurrent control edit is preserved; a changed sample/reference rejects the stale commit.

On Windows, worker operations use UTF-8 drive paths and wide Win32 calls.
Open project directories deny delete sharing and reparse points are rejected.
New files use exclusive creation and write-through moves. Confirmed preset replacement
uses a verified backup. File buffers are flushed. Windows directory revalidation
does not provide Darwin directory synchronization, so directorySynced stays false.

Project-relative host restore verifies the root hint and both file/playable identities.
An explicit folder-relink request verifies the saved relative file under the selected root;
it does not scan elsewhere. Missing/changed hints retain the saved silent recovery patch.
Recovery editor/session commands are integrated under T071 and included in the
installed T089 candidate. Native project relocation remains pending; the successful
external-reference reopen smoke does not qualify project-relative recovery.

Legacy project references select only `Samples/MalevolentMucs/` under the
saved or selected root. Both folders enforce the same containment and identity
checks. A missing file never triggers a search in the other folder.

### Preset bank

`src/state/PresetBank.cpp` defines the twelve recipes in display order. The
build runs `scripts/generate-preset-demos.py` and verifies the four mono 48 kHz
WAVs against `scripts/preset-demos.json`. The generated translation unit embeds
the verified bytes in the binary. Only update the hashes after reviewing a
deliberate recipe change. Preserve the versioned demo identities of saved Sets.

`ImportService` uses the existing worker, asset reservation and cancellation
path for demos. Factory media carries an explicit reference kind and a versioned
identifier. Restore checks the file digest and decoded identity. The optional
PRN1 field carries the preset label after the existing optional RFL1 field.
It never instructs the loader to open a preset by name. Earlier chunks without
PRN1 remain readable. Older plugins cannot read the new extension or demo kind.

The settings format uses MRBLSET1, version 1 and a 92-byte header with the
same little-endian lengths and SHA-256 checks as a portable file. Its 776-byte
body holds a demo index, requested slice count and 64 ID/value pairs. There
is no audio payload. The worker checks every value and rejects duplicate IDs.
Both save paths share the transactional writer. A select on the same recording
publishes controls and slicing in one command. Demo replacement commits those
values with the prepared asset.

Run `make test TEST=preset_bank_tests`. Setting `MARBLS_RENDER_DIR` to an
existing absolute scratch directory also writes four-second interleaved stereo
float32 previews at 48 kHz and two editor snapshots. Use a new scratch folder
for each run. Automated renders do not establish listening or native acceptance.

### Portable preset internals

Save as `.marbls`. The load chooser also accepts `.mmucs` for validation.
The header, self-reference marker and playable identity domain are unchanged.

Portable files use a 92-byte versioned header, a bounded full state manifest and
canonical typed planar PCM, with separate SHA-256 hashes. The manifest uses an
internal self-reference resolved to the selected path and complete file hash on
load. The import/media contract specifies all offsets and bounds. Loading verifies
both sections and canonical playable identity within a reserved asset generation;
host restoration reads the payload directly and never creates an extraction library.

Saving leases the matching immutable sample and streams to an exclusive sibling.
An existing destination requires an identity/hash-bound confirmation token. Atomic
exchange retains the old inode until the new file and directory are synchronized;
failed or raced exchanges roll back when ownership allows. Postcommit cleanup
failures report the retained backup. Original source audio and the currently loaded
reference are protected even if overwrite was confirmed: choose a different name.
Save alone leaves the instance reference unchanged. T070 records the backend tests; T071 records session/editor integration. Native
qualification remains separate work.

### Asynchronous recovery commands

The editor Media menu submits operations to the existing instance worker. Its
single pending request, monotonic IDs and shared cancellation/publication mutex
also cover collection and portable saving. File I/O and fault hooks finish outside
the commit barrier; accepted cancellation cannot subsequently commit a reference
or report a successful overwrite. A durable save seals cancellation before optional
backup cleanup. Confirmations retain only an inspected destination token, with no
sample lease, and start a fresh preparation deadline after the user responds.

Portable loads use the same reserved media/state preparation path as host restore.
The bounded preview carries reference type, availability and a persistent restoration
marker. Controller polling refreshes the desired state's values and invalidates host
parameters even if a later job has already replaced transient operation status.
UI confirmation text and availability use one status snapshot. Source/controller
lifetime and native host acceptance retain their later qualification gates.

### Host automation timeline

Successful interactive media changes and accepted region/slice/Capture/Reset/New
Pattern actions advance a persistent per-instance change sequence. The controller
uses the pinned SDK's main-run-loop timer to send `IComponentHandler2::setDirty(true)`,
including when an import finishes after editor closure. Failed/cancelled work,
host restoration, audition, Panic and portable saving do not send this notification;
parameter gestures retain their normal automation notifications. Rejected dirty
notifications are retried, and disconnect/termination stops the timer. Hosts without
the optional interface remain usable; native Save/reopen behavior requires separate
qualification. The regression suite is `host_dirty_tests`.

`AutomationTimeline` owns 960 fixed point slots and 64 fixed queue cursors. Header
validation rejects unknown/duplicate IDs, invalid counts and absent queue objects
before ordinary point enumeration. Bypass points are admitted first; an unrepresentable
safety queue fails silent. Ordinary queues merge by timestamp then numeric ID, retaining
input order for duplicates within one parameter. At most 960 admitted points plus
one lookahead per known ordinary queue are read. Excess points increment the visible
dropped-input count; invalid headers suspend processing until valid setup.

Per-sample evaluation uses no host calls or allocation. Continuous values interpolate
in normalized space from offset -1; discrete values step at their offsets. Exact
continuous endpoints survive state serialization and empty blocks. An accepted editor
change replaces a prior endpoint when its physical value changes. A bypass-on event
still suppresses same-offset triggering if a later duplicate turns bypass off.

The SDK automation suite compares all 64 IDs across equivalent 1/64/257-frame
partitions and guards actual processing entries. MIDI sharing of the input capacity,
full transport handling and native automation acceptance remain later tasks.

### Adjustable lane polyphony

Each lane has a saved, automatable Polyphony choice (1–8, default 8), IDs
`0x30B`, `0x32B`, `0x34B`. Existing descriptor indices remain stable; the three
new descriptors are appended. Numeric-ID automation tie ordering is explicit.
All active voices, including releases and audition, count against the lane limit.
Lowering it preserves existing one-shots and rejects new events until below the
limit; raising it permits additional events immediately. Storage remains 24 voices.

The current state envelope is version 3 with 64 parameters/endpoints; the value model
and engine schema stay at 1. This is a greenfield application: only the current envelope
is accepted, with no migration or backwards-compatibility promise for development builds.
Unsupported versions preserve the previous patch. The `MMUCSTA1` magic remains unchanged.
`tests/fixtures/state-v1-polyphony.bin` is an owned synthetic pre-change archive
from `test::savedPatch()`, retained as a rejection fixture with no audio or user recordings.

### Beat trigger modes

Each lane's Trigger Mode chooses Rhythm (default), Beat or Random during Host
playback. Beat Interval offers 1/8, 1/4, 1/2, 1, 2 and 4 quarter-note beats,
default 1. Random independently selects from all six gaps; it ignores the disabled
Beat Interval selector. Current X still determines sample mapping at voice start.

The scheduler uses fixed storage, separate deterministic lane RNG streams and the
existing bridge latency. State envelope 3 adds scheduler continuation/baselines and
six parameters (64 total); older envelopes are rejected. Capture/Reset,
New Pattern, Repeatable/Fresh and portable saves include random timing state.
Evidence and editor images are in
`tests/qualification/evidence/automated/T045/beat-trigger/`. The version-2 fixture
`tests/fixtures/state-v2-beat-trigger.bin` was generated with the prior codec from
`test::savedPatch()` and is also retained only as an unsupported-version rejection fixture.

### Bounded MIDI clocks

MIDI and automation admission share 960 pending slots, after reserving any clocks
carried from the preceding block. Bypass is admitted first. Ordinary automation and
MIDI groups merge by timestamp, with numeric parameter IDs before MIDI at a tie.
The event reader visits at most 2,880 SDK entries (three lane notes per group slot),
folds equal timestamps using the final input-order velocity per lane, and reports
unread excess. Disabled lanes are filtered after same-offset automation.

The bridge assigns distinct groups to successive available 32 kHz ticks, supplies
explicit HIGH|RISING flags to the original external t/X inputs, and starts only the
requested lanes when that frame reaches the output side. Mapping latches at delivery.
Queued requests remain transient; saved partial input flags and core continuation
survive recall without replaying incoming notes. Panic, bypass, stop, source changes
and reinitialization flush queued requests. Capture while transport runs waits for
a complete native group in both trigger modes.

The footer shows dropped inputs/voices and queued clocks. Its tooltip reports the
maximum clock wait in milliseconds, separately from fixed plugin latency. A rate
change clears this sample-counted diagnostic. Native MIDI acceptance and sustained
callback timing remain separate qualification tasks.

### SDK lifecycle and render qualification

`make test TEST='vst3_lifecycle|vst3_instance_lifecycle|performance_status|vst3_offline_parity'`
checks transport/cycle metadata, initial/captured/Fresh restart, immediate restored
offline playback, impulse alignment and silent tail flushing, detached controllers,
independent instances and guarded processing. The same renderer and decoder are used
in real-time and offline modes. Missing Host context silences playback; MIDI can run
with no transport. Empty notifications do not create a missing-context warning.

`make qualify-vst3 PRESET=release EVIDENCE=build/evidence/vst3-new` runs ten captured
16-bar timelines per supported rate. It compares fixed partitions
1/7/64/128/257/512/1024/4096/65536 and seeded variable blocks (with zero notifications)
against real-time 64-frame blocks. It preserves saved states, owned source media,
event CSVs, audio SHA-256 values, errors and separate voice-overload progression
checks. The command uses six independent capture workers and preserves 60 separate
fixture directories. The executable also accepts optional rate and trial arguments
for a focused rerun; aggregate all six rates and ten trials before claiming T088.
Separate fixture directories can run concurrently because their media and instances
are independent.
This is deterministic correctness qualification, not native deadline measurement.
The runner invokes `scripts/verify-vst3-replays.py EVIDENCE` after all captures finish.
It rejects incomplete logs, missing trials/partitions,
changed source/binary identities, out-of-tolerance comparisons and absent overload
evidence. `--output PATH` writes a new checksum manifest only after all checks pass.

`Vst3Processor::setEventObserver` installs an optional immutable event observer only
while processing is stopped. Qualification observers must use preallocated bounded
storage; ordinary instances have no observer. The callback includes admission/drop
decisions and the exact rendered frame, without altering generator advancement.

The actual `process` and `setProcessing` entries record durations in a fixed 4096-slot
ring. An independent off-audio monitor drains it, including while imports block or
the editor is closed. `PluginSession::timingReport()` provides producer/consumer counts,
maximum and histogram, missing/invalid records, and strict unrounded quarter-block
deadline results. Acceptance requires host-established quiescence and a complete drain.
The UI polls at 30 Hz and exposes losses, deadline misses, non-finites and limiting in
the footer tooltip. Debug/sanitizer deadline misses do not establish native performance;
missing records invalidate timing acceptance rather than concealing an unknown maximum.

## Standalone SDK scheduling and profiling

Use the two sustained **Ableton Live** runs on the exact candidate to decide
SR-009. Keep the 18 SDK functional configurations, native resource checks and
listening requirements separate. The SDK stress host below measures scheduling
sensitivity and CPU cost. A miss is a failed diagnostic at the same threshold.
It neither invalidates a passing Live trace nor proves a hardware dropout.
A clean SDK run cannot qualify Live.

Build the external host and use a fresh output directory. The example uses
the owned 30-second S01 fixture from the sustained setup.
Its saved state refers to local media. Keep the media and bundle fixed when
comparing modes. Run these tests separately from builds and Live playback.

```sh
set -e
cmake --build --preset release --target bundle_transport_probe
out=$(mktemp -d "$PWD/build/sdk-stress.XXXXXX")
for mode in default realtime burst
do
  build/release/tests/bundle_transport_probe --stress "$mode" \
    build/release/MARBLS.vst3 build/native-sustained-20261208/states/S01.bin \
    "$out/$mode.wav" "$out/$mode.bin" > "$out/$mode.json"
  python3 -B scripts/sdk_stress.py "$out/$mode.json" "$out/$mode.bin" > "$out/$mode-report.json"
done
cmp "$out/default.wav" "$out/realtime.wav"
cmp "$out/default.wav" "$out/burst.wav"
```

All three modes use VST3 kRealtime on a dedicated thread, 48 kHz, 128 frames,
120 BPM, three pitch ramps and 21 seconds playing followed by one stopped.
The host preallocates the trace, stereo output and automation storage. It writes
files after joining the worker. The existing offline transport probe is unchanged.
The optional `--history` suffix selects the separate T100 HistoryProbe class
for monitored pressure trials. The acquisition script
arms the actions and collects their receipts.

Both paced modes wait for absolute Mach deadlines derived from the original
frame timeline. Only `realtime` requests a Mach time constraint on the worker.
The period and constraint are one block. Darwin grants half a block of
computation for the quarter-block request on this machine. The host verifies
the policy before and after playback and stops on an unexpected grant.
`default` uses ordinary scheduling. `burst` runs without pacing. No mode
joins the audio device or reproduces Live's internal scheduler.

The [analyzer](../scripts/sdk_stress.py) reports process durations and wake
delays in Mach ticks and thread CPU in nanoseconds. It checks every record,
including stopped calls. A callback that reaches the exact quarter-block
limit is late. The CPU classification accounts for clock bracketing and
1 µs uncertainty. A gap indicates thread CPU below budget with elapsed time
at or above it. It cannot identify a preemption or blocking cause.
`finished_after_period` also includes wake delay and host setup before
process entry. See the matched trials
for profiling overhead and separate instrumented results.

## Qualification dispositions and candidate cleanup

T092 reopened on 2026-12-15. The external Live test host
timed the staged binary. The first run exceeded the deadline. The
repeat passed
with the same Set and binary after background applications were closed.
T093 passed one 30-minute Live run at
48 kHz and 128 frames on the same binary. The other 17 configurations have
SDK functional coverage only. The [T094 external host](../tests/qualification/native-resource-response.md)
automates portable saves, replacements and resource sampling in Live.
With 192 kHz sources, the [optimized reader](SINC_READER.md) reduced the
original run's
449 misses to zero in the short Live retest.
The automated controls include separate paced SDK
misses. Repeat sustained qualification before extending the earlier results to eac237ef.
The retirement and shutdown test
observed all three waits and cancellation during termination. In the
Live editor trials
all measured requests showed status within 80 ms. One callback missed budget
on the first transport start. The repeat had no misses. The allocation trials
measured direct heap use and the full instrument image in a separate
diagnostic build. Indirect allocations remain unresolved. The longer
workload missed deadlines with the editor both open and closed.
The extended Live comparison
reproduced the misses without the meter. Release 0c80cff3 and its diagnostic
copy recorded zero after the silent-window optimization. SDK tests
retain paced failures and a whole-process SDK allocation history.
The Live history
on 0c80cff3 closes the T094 allocation measurement with a conservative
bound covering indirect calls. Full automation and SDK playback
passed on the optimized source. Sustained and listening evidence still
belongs to 500143ee.
T090 is accepted on user report; final-candidate lifecycle revalidation remains open.
T097 listening passed 36 rows on 500143ee,
and T091 is accepted
with real-time loop and seek coverage. Final-candidate prerequisites remain outstanding.

The December 11 cleanup
removed the in-plugin batch runner, timing clipboard export, resource sampler,
lease journal and automatic replacement driver. The ordinary timing monitor,
status display, portable-save lease and host dirty notifications remain.
Run `ctest --preset dev -R '^plugin_distribution$'` after a full build to check
the module and product sources. The external evidence verifiers remain available.
The import verifier test creates a synthetic journal from four SDK imports and
portable saves. The plugin cannot read or execute a batch plan.

Native observations
apply only to the recorded executable. Earlier evidence remains tied to each
historical candidate. Final qualification and release acceptance are pending.

T037 passed on that cleaned executable in Live 12.2.7 on macOS 26.6.2.
The native chooser recorded 458 accepted fixtures and 51 expected rejections.
Independent source-rate PCM comparisons covered all accepted imports, and native
instrument playback passed for the same 458 fixture IDs using archived verified
PCM. The Live-format comparison recorded 363 acceptances and 146 rejections.
Both Finder drop checks passed. [Native import procedure and evidence](../tests/qualification/native-import.md)

## Local source staging

Use `python3 scripts/package-source.py --marbls build/marbls-stage-new` with
a fresh destination for the renamed build. Its own T100 receipt pins the
executable and build inputs. The following earlier commands apply to historical
MalevolentMucs workspaces and receipts only.

From this checkout with the T097 Release bundle present, run
`python3 scripts/package-source.py build/new-stage` with a fresh destination.
The script verifies the listening inputs, pins and copied bundle signature.
Compare the SHA-256 of source.tar.gz and files.json with manifest.json.
The latter records changes relative to Git HEAD within the archived paths.
Extract source.tar.gz in an empty directory and run `make plugin PRESET=release`
there using the pinned build environment above. This needs no fixture audio.
The evidence tree, planning workspace, generated test inputs and private
recording manifests stay in the checkout. Run evidence and plan checks there.
The staging command targets this particular listening receipt. A new binary
needs its own matching source inventory and qualification record.

For the optimized `0c80cff3` build, run
`python3 scripts/package-source.py --optimized build/new-optimized-stage`.
This uses the pinned T100 recheck inventory
for the executable and build inputs. The manifest records listening as pending.
The default command still requires the original T097 build and listening inputs.
Both commands require the checkout with its evidence tree and a new destination.

For the local Release with off-audio sinc preparation, run
`python3 scripts/package-source.py --prepared build/new-prepared-stage`.
This requires the exact `e76c6eea` executable and its
build input hashes.
Run `python3 -B tests/support/PackageSourceTests.py -v` to check the receipt
selection and archive exclusions. The manifest leaves native and listening
qualification pending. The earlier `--tempo` option selects `759e3ba7`.
