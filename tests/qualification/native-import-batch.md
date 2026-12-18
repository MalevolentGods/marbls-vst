# Temporary native import batch runner

**Removed on December 11, 2026.** The cleanup record
covers source and module checks. Current builds cannot execute plans. The commands
and menus below document historical evidence only. For the current candidate use
[ordinary native imports](native-import.md).

The 2026-12-04 native batch
passed 501 import/decoded-content rows; the 2026-12-05 boundary run
passed the remaining eight on the same candidate. Full T037 remains PENDING.
This historical development aid ran sequential imports and portable saves in
an isolated Live Set. Its results remain tied to the original executable.

## Required removal before GA

**Remove this instrumentation before general availability (GA).** This is an
explicit T100 release gate, requested by the user on 2026-12-04. Hiding the menu or
leaving the runner disabled is not sufficient. Remove:

- `src/ui/ImportBatch.h` and `src/ui/ImportBatch.cpp`, including the CMake source entry.
- The Option/Alt-only Media menu item, batch chooser, public batch entry points,
  owned runner, polling and control-disabling hooks in `PluginEditor.h/.cpp`.
- Runtime runner integration tests, or replace them with checks establishing that
  the final editor has no batch entry point. Offline evidence preparation,
  verification tools and historical evidence may remain developer-only files.

Rebuild the final candidate, record its source/bundle/executable hashes and
signature, run affected automated/editor/import regression checks, and repeat
the required native smoke/import and other final-candidate qualification checks.
Confirm the normal chooser, drop, cancel and media workflows still work and the
hidden menu entry is absent. Evidence from the temporary binary does not qualify
the rebuilt GA binary automatically. Reconcile T098–T100 documentation, packaging
and evidence against that final candidate. Leave T100 unchecked until removal
and the required final-candidate validation are complete.

## Historical preparation and execution

Build with the pinned toolchain:

```sh
make build TARGET=import_batch_tests
make build TARGET=inspect_import_state
make plugin PRESET=release
python3 scripts/native-import-batch.py prepare \
  --candidate build/release/MalevolentMucs.vst3/Contents/MacOS/MalevolentMucs \
  --inspector build/dev/tests/inspect_import_state \
  --output /private/tmp/mmucs-import-smoke \
  --select 'WAV-pcm-8000-1ch-16bit' --select 'FLAC-flac-8000-7ch-*'
```

The destination must be new. Preparation verifies fixture/oracle hashes and
copies only selected project-owned fixtures. The default per-file limits are
100 MiB source and 128 MiB oracle; exclusions are explicitly PENDING in the plan.
Use smaller batches to fit the runner's 1 MiB plan limit. Oversized/source-duration
boundary qualification remains separate unless explicitly included with larger
limits and appropriate disk capacity. Never skip a new candidate's rows merely
because they passed on an older candidate.

Install/reload the exact candidate only with existing explicit installation
authorization as required by [native-import.md](native-import.md). Record the
actual Live version, OS, audio settings, loaded binary identity and native UI
observation separately. Stop transport, disable incoming MIDI and use a disposable
plugin instance in an isolated Set. Keep its editor open. Hold Option/Alt while
opening **Media**, choose **Run import qualification batch...**, and select the
prepared `plan.json`. One chooser interaction starts the entire selected batch.

The runner refuses busy/playing instances, unsafe source paths and existing results.
It disables editor changes during the batch; Cancel or editor close aborts it.
An external media operation, transport/MIDI activity, processing fault, journal
failure or 60-second operation watchdog also aborts. The watchdog is not a timing
pass. Each successful import saves its decoded payload; each rejection records
the error and checks retention of the previous sample. It does not restore the
pre-batch patch; the last accepted fixture remains loaded.

## Verification and scope

```sh
python3 scripts/native-import-batch.py verify /private/tmp/mmucs-import-smoke/plan.json
```

Verification checks the plan snapshot, hash-bound original fixture manifest,
executing module hash, prepared candidate
and inspector hashes, ordered journal, source/oracle hashes, portable section
hashes, decoded state, channel mapping, duration and independent PCM values.
Comparison uses zero additional alignment, except the original manifest’s fixed
529-frame reference lead for the two untagged MP3 fixtures, with identical full
frame counts and every trailing output sample checked for zero. The explicit
non-finite fixture expects replacement with zero and the sanitization warning;
non-finite plugin output always fails. No alignment search is performed.
PCM comparison streams bounded chunks. Rejections caused
by cancellation, changed sources, I/O, allocation or identity mismatch do not count
as expected format rejection. Missing rows stay PENDING; malformed evidence fails.
Keep the candidate and inspector files unchanged until verification completes.

The resulting `results/verification.json` describes only the executed batch's
import/decoded-content layer. Skipped fixtures remain PENDING even when the
selected batch passes. The tool records module identity and a reported executable
path but cannot establish an actual observed Live session by itself. JUCE may
report the plugin module in the journal’s `host_path` field on macOS; independently
establish the actual host using process identity and UI observation. SDK runs are
automated evidence only.
Attach an independent native observation before describing a run as native.
The tool never promotes the historical native matrix automatically.

The T094 response-instrumented build
adds `response_measurement_schema: 1` to the journal header and two integer
nanosecond values per completed row:

- `request_acknowledgement_nanoseconds`: steady-clock time around the ordinary
  replacement request API. This is API response, not visible UI acknowledgement.
- `request_to_observed_terminal_nanoseconds`: time from immediately before that
  request to the runner observing Ready or rejection. It includes worker/queue
  time and message-thread polling delay; a successful row also requires matching
  preview/metadata generation. Portable-save time is excluded.

The verifier checks complete, nonnegative integer values and acknowledgement
before terminal observation, and retains them under each row's
`response_measurement`. Older journals without these measurements remain valid
for their original content scope. No timing acceptance is inferred from content
PASS or the old `performance_passed` flag. Record candidate identity, workload
and native observations separately. The runner still stops on playback/MIDI and
does not measure visible UI latency, attributed allocations or concurrent leases.

Live's own format acceptance, representative native chooser/drop/cancel behavior,
instrument output, listening, recovery, timing and release qualification remain
separate required checks. Running the batch does not complete T037 or T100.

### Abort diagnostics (2026-12-09)

New temporary candidates include a `diagnostic` object on ABORTED finish records.
It snapshots service stage/error, request IDs and byte/frame progress before the
runner cancels its request. `request_to_abort_observation_nanoseconds` measures
request entry to abort observation for the recorded `phase` (import or portable
save); it is omitted before a request exists. On supersession, the observed service
request may differ from the runner request; do not attribute its progress to the
fixture. These fields explain failures only and never promote completed rows.
Preserve failed journals and prepare a new destination before retrying.
