# External native instrument batch renders

For T076 collection/relocation Trials 03–10, use the separate
[`collection` workflow](native-collection-batch.md). It reuses preparation and
host-structure checks, manages owned moves and verifies native checkpoints; it
does not replace actual plug-in collection/relink/Reset actions with generated state.

This developer-only harness prepares isolated Live Sets and verifies exports. It
uses archived, independently verified PCM from the retired import runner.
It qualifies offline playback of that PCM. A new candidate requires independent
import validation. Decoder and playback candidate hashes remain separate.

**Generated Set preparation is experimental until the native pilot passes.** The
template is the hash-bound Live 12.2.7 instrument Set that passed the earlier
matching-rate WAV render. XML inspection and synthetic tests are not proof that
Live loads a generated Set. Do not promote an instrument row without a real export
and independent host observation. Other Live versions require a newly qualified
template adapter, not removal of the version check.

The 2026-12-05 native run
passed the one-track control, eight-track mixed pilot, both native-save/reopen
repeats, and all 454 accepted ordinary fixtures on the recorded Live 12.2.7
candidate. This qualifies that template/candidate combination at eight tracks;
it does not transfer qualification to a new binary or larger batch size. The
cleaned-candidate run
qualified its own 32-track pilot with load and process RSS evidence and completed
all 458 accepted playback rows on that build using archived PCM.

## Commands

Run from the repository root using the pinned toolchain:

```sh
make build TARGET=render_batch_state
python3 tests/support/NativeRenderBatchTests.py build/dev/tests/render_batch_state

python3 scripts/native-render-batch.py prepare \
  --candidate build/release/MARBLS.vst3/Contents/MacOS/MARBLS \
  --select WAV-pcm-48000-2ch-16bit --batch-size 1 \
  --output /private/tmp/marbls-render-control

python3 scripts/native-render-batch.py prepare \
  --candidate build/release/MARBLS.vst3/Contents/MacOS/MARBLS \
  --pilot --output /private/tmp/marbls-render-pilot

python3 scripts/native-render-batch.py prepare \
  --candidate build/release/MARBLS.vst3/Contents/MacOS/MARBLS \
  --remaining --output /private/tmp/marbls-render-ordinary
```

Destinations must be new. An incomplete preparation is preserved for diagnosis;
retry into a new destination. `--select` accepts repeated fixture IDs or patterns;
every pattern must match an accepted row. `--pilot`, `--remaining`, and `--select`
are mutually exclusive. `--remaining` means the accepted ordinary archive except
the eight pilot fixtures; it does not imply they have already passed rendering.
The index and all rows remain PENDING until native verification.

The default archive contains 454 accepted ordinary fixtures. The eight pilot
fixtures plus 446 remaining fixtures give 57 batches at eight tracks, with the
single-track control an additional export. `--batch-size 16` and `32` are supported
but not qualified by the eight-track pilot. Large boundary payloads over 100 MiB
are refused in ordinary mode and require separate qualification. No expected-rejection fixture is
treated as an instrument-output row. Preparation hashes original sources without
modifying them and verifies the existing decoder comparison before copying PCM.

Each batch contains `plan.json`, `prepared.als`, the state chunks, owned `media/`,
an empty `exports/`, structural inspection, and `observation.pending.json`.
Absolute payload references mean these prepared directories must stay at their
original location. To relocate a batch, prepare it again at the new destination.
The imported portable files are unchanged; only separate host state chunks bind
their paths and deterministic playback controls.

### Individual boundary runs

Use `--boundary --batch-size 1 --select EXACT_ID` with the separately verified
boundary import run. The mode accepts only one of the four named accepted
boundary fixtures, caps its portable payload at 512 MiB, and refuses pilot,
remaining, wildcard/multiple selections and ordinary fixtures. The ordinary
100 MiB limit is unchanged. Keep each boundary in a fresh output directory:

```sh
python3 scripts/native-render-batch.py prepare \
  --candidate build/release/MARBLS.vst3/Contents/MacOS/MARBLS \
  --import-run build/native-import-boundaries-20261204 \
  --boundary --batch-size 1 --select pcm-duration-192000-57600000 \
  --output /private/tmp/marbls-render-boundary-192k
```

The source-size cases are `boundary-2147483648-audio` and
`boundary-2147483648-video`; the duration cases are
`pcm-duration-48000-14400000` and `pcm-duration-192000-57600000`.
Use the same native load/save/inspect/export/verify sequence, with per-case memory
observations. The duration cases use 604 beats (length **151.0.0** at 120 BPM),
14,496,000 stereo frames at 48 kHz. Split long Increment sequences into bounded
computer-control calls and reobserve the current value after an interruption.
Never restart or overwrite an export just because a UI call was interrupted.

The four native boundary renders
pass on the recorded candidate. Both five-minute source fixtures are silence;
their full-length silent outputs do not establish audible continuity or event
termination. The oracle scans every PCM byte in bounded chunks before applying
the mathematical zero-input identity; otherwise it uses the complete sinc model.
This does not relax any output comparison or bypass source identity checks.

## Native execution: Codex or manual fallback

Use the same procedure for automated computer control and manual export. The
Python tool deliberately does not synthesize input or operate Live itself.

1. Preserve the current Set and any unsaved edits. Stop transport. Confirm the
   installed and loaded candidate matches the complete bundle inventory and
   executable hash in the plan. Record Live PID/version/executable hash, loaded
   module path, OS, architecture, audio buffer, and loading/memory observations.
   Use a process/module listing plus an independent native UI observation; hashing
   an installed file alone is not proof that Live loaded it.
2. Open `prepared.als`. The control contains one track; the pilot contains R01–R08.
   Do not open plugin editors. Resolve no missing-media warning silently. Record
   loading time and Live RSS before/after. After a 60-second loading deadline or
   an unexpected dialog, stop and preserve the failure for manual investigation.
3. Save As `native.als` inside the same batch directory, preserving `prepared.als`.
   This may create a Live Project directory: if so, record its actual relative
   Set path in the observation. Run `inspect` against the saved file before export.
   A state mismatch is a failure, not permission to rewrite expected state.
4. Set Live's processing rate to 48 kHz and record it. Select all fixture tracks,
   then Export Audio/Video: **Selected Tracks Only**, start 1.1.1 (zero beats),
   length exactly `settings.length_beats`, WAV, 32-bit float, 48 kHz, No Dither.
   Disable normalization, mono conversion, Render as Loop, return/main effects,
   MP3 encoding, and analysis-file creation. Record a screenshot or complete native
   settings observation before starting the export. Track faders must remain unity.
5. Export once into the batch's empty `exports/` directory. Each filename must
   retain the delimited R01/R02/etc. identifier. Do not overwrite a previous export.
   For a single selected track, explicitly include `R01` in the filename: Live
   does not necessarily append the track name. Commit numeric range edits and
   reread the entire dialog before Export. Native accessibility Increment/Decrement
   actions worked in the qualified run; typing a value followed by Tab produced
   an initial export with the wrong length despite a transient displayed value.
   Wait for Live's completion UI and then verify the files. Ordinary pilot exports
   have a 120-second watchdog; exceeding it means BLOCKED/investigate, not PASS.
   A stable file size alone does not establish completion.
6. Copy `observation.pending.json` to a new `observation.json` and fill its fields
   from the observed run. Set `status` to `COMPLETE` only after native completion.
   Supply exact relative export/Set paths, host/candidate hashes, `pid`, OS and
   buffer settings, observer/time, and paths plus SHA-256 hashes for the saved
   module/UI observation and export-settings evidence. Do not fabricate a missing
   measurement; nullable loading/RSS fields can remain null with an explanation in
   the native observation artifact. Settings must match the manifest exactly.

```sh
python3 scripts/native-render-batch.py inspect \
  /private/tmp/marbls-render-pilot/batch-001/plan.json \
  /private/tmp/marbls-render-pilot/batch-001/native.als

python3 scripts/native-render-batch.py verify \
  /private/tmp/marbls-render-pilot/batch-001/plan.json \
  --observation /private/tmp/marbls-render-pilot/batch-001/observation.json \
  --result /private/tmp/marbls-render-pilot/batch-001/verification.json
```

Verification writes a failure report and returns nonzero for missing files,
unexpected WAVs, wrong settings, stale hashes, or audio disagreement. A failed
batch promotes no matrix rows. After correcting an interrupted UI operation,
resume against the same plan with a new observation/result filename; preserve all
failed attempts. To rerender, use a newly prepared directory rather than overwrite
the prior export. First qualify the one-track control, then all eight mixed cases,
then repeat both after reopening their native-saved Sets without plugin editors.
For the repeat, prepare a fresh directory, open and Save As its native Set, switch
away, then reopen that native Set before its first export. This preserves both
runs and keeps each batch's `exports/` inventory unambiguous. The ordinary run
also reopened each inspected native Set before exporting. An expected rendering
progress dialog is not completion: continue observing within the watchdog until
Live returns to its main window; preserve a timeout or unexpected dialog as a
blocked attempt.

The pilot covers 48 kHz mono/stereo WAV, 44.1/96 kHz stereo WAV, six-channel FLAC,
ALAC, Vorbis, and MP3. Compare the control with the archived passing WAV using the
same fixed sample coordinates; the generated render may have additional silence.
At most one Live Set is operated at a time. A loss of computer control transfers
the same checklist to the operator; it does not waive native evidence requirements.

## Oracle and evidence boundaries

The oracle independently evaluates the documented Kaiser-windowed sinc kernel,
table interpolation, full-support normalization, zero extension, output-frame
duration, short-event fade scaling, mono equal-power centering, stereo balance,
gain and saturation. It never calls production DSP. The PCM is memory-mapped and
render comparisons stream 4096-frame chunks. No whole boundary WAV is loaded.

All exports are stereo at 48 kHz, MIDI note 38/velocity 127 at frame 48000, full
slice, forward, zero transpose/modulation, unity lane level, center pan, −12 dB
output and 5 ms fades. Live's compensation of the declared latency fixes the
expected exported onset. There is no offset search, gain fit, or trimming.
Maximum absolute playback error must be at most `1e-5`; pre/post-event silence
must be exactly zero. Export length, channel order and every finite sample are
checked. The source's existing lossy decoder tolerances do not loosen playback
tolerance: playback is compared with its independently verified decoded PCM.

Decoder comparison remains separately bound to the original import candidate,
including fixed MP3 trim and non-finite sanitization policies. Reusing these PCM
files after rebuilding the plugin qualifies only that new candidate's playback,
not its import path. Native Live format acceptance is a third, separate column.

`reconcile` creates a **new derived matrix**, leaving the historical matrix intact.
It checks native evidence and hashes again and reruns audio comparisons before
promoting only instrument-output fields on the matching candidate:

```sh
python3 scripts/native-render-batch.py reconcile \
  --matrix tests/qualification/evidence/native/us1-import/batch-20261204/matrix.json \
  --reports /private/tmp/marbls-render-pilot/batch-001/verification.json \
  --output /private/tmp/marbls-render-pilot/instrument-matrix.json
```

T037 remains pending until all its required evidence is complete. This harness
does not qualify real-time/freeze parity, listening, callback timing, clean-install
recovery, or T100. The runner has been removed. Native revalidation of the
rebuilt candidate remains required before GA.
