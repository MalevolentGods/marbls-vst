# External collection harness — Trials 03–10

This extension to `native-render-batch.py` prepares **eight independent Live
Projects**, manages owned fixture moves, and verifies native collection/recovery
checkpoints. It does not issue input to Live or add a runner to the plug-in.
Trials 01–02 and their existing evidence are preserved. The full
[T076 procedure](native-project-collection.md), including isolated failure/conflict
cases and listening, remains required. Preparing Sets or passing tooling tests
never qualifies a native trial.

The extension uses the existing hash-bound Live 12.2.7 template and verified PCM
archive. Its separate launch Sets have one R01 track and a four-beat MIDI clip.
Qualify the first int32 and float32 trials natively before treating this new
workflow as established. A different Live version requires a qualified adapter.

## Prepare and resume

```sh
make build TARGET=collection_batch_state
make build TARGET=render_batch_state
python3 tests/support/NativeCollectionBatchTests.py \
  build/dev/tests/collection_batch_state build/dev/tests/render_batch_state

python3 scripts/native-render-batch.py collection prepare \
  --candidate build/release/MARBLS.vst3/Contents/MacOS/MARBLS \
  --output build/native-collection-trials-03-10

python3 scripts/native-render-batch.py collection summary \
  build/native-collection-trials-03-10/index.json
```

Use a new output directory. Incomplete preparation is retained for diagnosis.
Each `trial-NN/plan.json` binds the candidate bundle, read-only state helpers,
harness tools, verified import archive, and owned source. Plans and completed
records are immutable. A changed binary/helper/tool requires a fresh preparation;
results do not transfer to the final GA candidate automatically. Only the owned
Project moves; keep the encompassing harness directory at its original path.

| Trials | Storage | Collection route | Working transpose after Capture |
|---|---|---|---|
| 03, 07 | int32 PCM | Exact source copy | +7 semitones |
| 04, 08 | float32 PCM | Exact source copy | −5 semitones |
| 05, 09 | int32 PCM | Typed-WAV fallback | +7 semitones |
| 06, 10 | float32 PCM | Typed-WAV fallback | −5 semitones |

All fixtures are owned stereo 48 kHz, 3,000-frame deterministic signals. Capture
at zero transpose, then change only working Lane 2 transpose. New native Capture
and collection actions are required per instance; the harness does not synthesize
successful capture, collection, or relink states. The initial portable state is
only a launch aid: each baseline must show an actual external import from its
owned `sources/` path and a distinct retained capture.

## Native observations

Codex computer control or an operator performs the native steps. The Python tool
never drives Live's export UI. There is one export action per checkpoint requiring
audio, and no export at the two save-only checkpoints. Keep the ten independent
Project trials; combining them into one eight-track Project would change the test.
The harness automates preparation, evidence hashes, comparisons, moves and resume,
not the collection actions under qualification. It cannot solve the computer-control
limitation that sometimes requires the operator to foreground a floating editor.

For each trial, copy `context.pending.json` to a draft, fill it from observed
Live/OS/driver/module evidence, and set `status` to `COMPLETE`. Supply the loaded
module path and a nonempty `evidence/` file recording process/module listing and
independent native UI observation. Record actual PID, host executable, OS,
architecture, processing rate and buffer; do not infer loaded identity merely from
an installed file. The context can be reused within that unchanged native session.
Start a new context filename after restarting Live or changing its setup.

The `seal` command calculates hashes of existing files; it does **not** infer
completion, fill action flags, or convert a pending observation into a pass:

```sh
python3 scripts/native-render-batch.py collection seal \
  build/native-collection-trials-03-10/trial-03/plan.json \
  --context --input /private/tmp/context-draft.json \
  --output build/native-collection-trials-03-10/trial-03/context.json

python3 scripts/native-render-batch.py collection observe \
  build/native-collection-trials-03-10/trial-03/plan.json baseline \
  --output /private/tmp/trial-03-baseline-draft.json
```

Fill the generated draft from actual native work: action flags, observer/time,
actual saved Set path, UI evidence, settings evidence and completion. Evidence and
artifact paths are relative to that trial directory. Point `context` at the sealed
context. Retain native screenshots or complete accessibility observations under
`evidence/`; recording a JSON claim alone does not establish native execution.
Use a fresh draft/output filename for each attempt.

```sh
python3 scripts/native-render-batch.py collection seal \
  build/native-collection-trials-03-10/trial-03/plan.json \
  --input /private/tmp/trial-03-baseline-draft.json \
  --output build/native-collection-trials-03-10/trial-03/baseline.observation.json
python3 scripts/native-render-batch.py collection record \
  build/native-collection-trials-03-10/trial-03/plan.json baseline \
  --observation build/native-collection-trials-03-10/trial-03/baseline.observation.json
python3 scripts/native-render-batch.py collection status \
  build/native-collection-trials-03-10/trial-03/plan.json
```

`record` performs verification before installing an immutable `records/STAGE.json`.
Failures go to separate `attempts/` files and never advance a checkpoint. Correct
an observation or rerun a failed native stage into a fresh saved Set; retain failed
exports separately before producing the required `exports/STAGE.wav`. Do not
replace any export or Set already bound to a successful record. `status` rechecks
all prior evidence and reports the next stage or required move. Unexpected dialogs,
missing files, corruption, or lost native control remain blocked/pending rather
than being inferred successful. Use the render procedure's native completion
observations and watchdogs; file appearance alone is insufficient.

## Checkpoints for each Project

Stop transport and preserve the user's Set before starting. Open
`trial-NN/launch/prepared.als`, select R01, import the owned `sources/*.wav`,
Capture Pattern, and edit Lane 2 transpose as listed above. Save As
`Trial NN.als` under `trial-NN/original/`; Live normally creates
`original/Trial NN Project/`. Record the actual Set path in the baseline observation
instead of making an unnecessary extra save merely to match the template filename.
Subsequent checkpoint Sets must be distinct files inside that Project.

| Stage | Required native work | Export |
|---|---|---|
| `baseline` | External import, Capture, distinct working edit, native Save As | `exports/baseline.wav` |
| `collected` | Media → Collect Sample Into Project; select `original/Trial NN Project`; observe Save the Live Set instruction; save `collected.als` | None |
| `collected-reopened` | Close by switching to a safe Set, reopen `collected.als`, save `collected-reopened.als` | `exports/collected-reopened.wav` |
| `moved` | After journalled project move, open moved `collected-reopened.als`; observe Missing Sample or Ready; save `moved.als` | `exports/moved.wav` |
| `relinked` | If missing, Media → Select Project Folder → `relocated/Trial NN Project`; observe recovery; save `relinked.als` | None |
| `recovered` | Close/reopen `relinked.als`, save `recovered.als` | `exports/recovered.wav` |
| `reset` | Reset to Capture; observe zero transpose; save `reset.als` | `exports/reset.wav` |
| `reset-reopened` | Close/reopen `reset.als`, save `reset-reopened.als` | `exports/reset-reopened.wav` |

For every export select R01, **Selected Tracks Only**, start **1.1.1**, length
**1.0.0** at 120 BPM, 48 kHz stereo float32 WAV, No Dither. Disable normalization,
mono, Render as Loop, return/main effects, MP3 and analysis-file creation. Observe
all settings and native completion. Each export must contain exactly 96,000 stereo
frames. Settings match the main harness, but collection comparisons use the
native baseline because these controls/slices deliberately differ from its fixed
forward, zero-transpose independent DSP oracle.

The `moved` observation requires actual `sample_status` (`Missing Sample` or
`Ready`). Missing requires exact silence and the old root hint; automatic recovery
requires baseline-matching audio and the new root. At `relinked`, set
`folder_relink_performed` only when that action was actually performed. When the
host recovered automatically, record that fact instead; a missing sample cannot
skip the explicit relink action.

## Owned moves and interrupted work

For typed fallback, run `hide-source` **after baseline verification and while the
sample remains loaded, before collection**. Its observation must confirm
`sample_still_loaded`; do not close/reopen first. For source-copy trials, hide the
owned source only after `collected-reopened` passes. Both routes then close the
Project before `move-project`; its observation must confirm `project_closed`.
Generate and seal observations just as for stages:

```sh
python3 scripts/native-render-batch.py collection observe PLAN.json hide-source \
  --output /private/tmp/hide-draft.json
# Fill observed action/context/UI fields, then seal to a new observation file.
python3 scripts/native-render-batch.py collection hide-source PLAN.json \
  --observation HIDE-OBSERVATION.json

python3 scripts/native-render-batch.py collection observe PLAN.json move-project \
  --output /private/tmp/move-draft.json
# Close this Project in Live, record that observation, and seal it.
python3 scripts/native-render-batch.py collection move-project PLAN.json \
  --observation MOVE-OBSERVATION.json
```

These commands only rename explicitly owned paths in that trial, preserve the
source under `unavailable-sources/`, and move the entire Project under `relocated/`.
They reject symlinks, incorrect stage order, changed inventories and existing
move destinations. Native macOS `RENAME_EXCL` prevents replacing a destination
that appears during the operation. An intent journal precedes each rename; a DONE
record follows inventory verification. For a tool interruption between those
steps, rerun the same command **without** `--observation`; it validates the retained
intent and exactly one matching source/destination before completing. Ambiguous
or changed paths stop for investigation. This is resumability of harness moves,
not qualification of interrupted plug-in publication or power-loss durability.
Historical Set records keep their original paths; verification maps them through
the recorded whole-project move. Previously recorded Set/audio/evidence hashes
are checked again, and new Set saves must not create extra collected media copies.

## Verification and remaining gates

The read-only `collection_batch_state` helper decodes state and compares the full
captured struct, provenance, sample identity, controls, region/slices, and working
restart/seed fields. It is a separate binary so this extension need not change the
existing render helper or invalidate its earlier manifests. Whole working runtime
state and instantaneous Reset-engine equality are reported separately: stopped
MIDI mode may continue clocking the live engine. Reset acceptance checks captured
controls/geometry/seed identity, unchanged capture and a repeatable reopened render.

Collected WAVs must retain all 3,000 stereo int32/float32 sample values exactly.
Source-copy trials additionally require byte-identical source files. Referenced-file
hash/size and project root must match; original provenance must remain unchanged.
Recovered and collection-reopen audio are compared to baseline at fixed sample
coordinates with maximum error ≤1e-5. Reset-reopen compares to the saved native
Reset render. Silent baselines, non-finite values, shifted/short exports, unexpected
media copies and changed evidence fail. There is no offset search, gain fit or
synthetic replacement of native state.

After all measured stages, the status is `MEASURED_PASS_LISTENING_PENDING` unless
actual listener observations are present. Add them later without editing stage
receipts using `collection listen PLAN.json --observation LISTENING.json`.
The listening JSON requires `plan_sha256`, `status` (`PASS` or `FAIL`), `listener`,
`notes`, `recorded_at`, and relative `evidence` plus `evidence_sha256` supporting the
listener's report. Never generate a listener pass from numeric comparisons.

Even eight `TRIAL_PASS` rows leave **T076 pending** until Trials 01–02 and the
separate cancellation, wrong-folder/changed-file, reuse/collision,
unwritable/constrained-volume and interrupted-publication checks are resolved.
Native Collect All and Save remains separately optional and NOT QUALIFIED.
