# T075 — human validation in a fresh environment

Status: **NOT RUN**. This is a handoff procedure, not a qualification result.
No local user-account changes are required or authorized for the agent. A human
can use a separate test Mac, a fresh supported installation, or an independently
provisioned test account. A second account is one option, not a product requirement.

## Scope and materials

This walkthrough implements [native portable recovery](native-portable-recovery.md).
T076 project collection has separate completed evidence; do not repeat those ten
trials for this task. T075 still needs ten portable trials and the additional
recovery cases below. Allow several sessions and preserve each checkpoint.

The December 8 **MalevolentMucs development candidate** and two generated fixtures are at:

- `/Users/Shared/MalevolentMucs-Qualification-20261208/`
- Repository copy: `build/portable-clean-environment-20261208/`
- Inventory and hashes: `manifest.json` inside either directory.

The executable SHA-256 is
`d436ae4f7c2a396d6694e92ba39dcb551e4c7379c996bbf0899958b5ce0e9512`.
This differs from the historical T089 candidate manifest. Record this candidate
explicitly; do not claim that historical validation transfers. That build included the temporary import
runner. For MARBLS, use a new staging folder and the current build receipt.
If testing another build, create a new inventory and evidence directory first.

The two WAV files contain short, generated stereo audio at 48 kHz: one int32 and
one float32. Keep a master copy outside the test environment and create an owned
copy per trial. Do not use or move personal recordings. For recognizable musical
listening, add authorized drum/voice/field copies and record their provenance;
those checks supplement the exact generated-fixture comparisons.

## 1. Establish and record the environment

1. Have a human provision the environment. Leave the existing production account,
   Live preferences, library, plug-ins and projects untouched. Password creation,
   first login and any Live authorization are human steps.
2. Use the named target: native arm64 Live 12.2.7 on macOS 26.6.2 (25G83). If another
   version is used, record it as additional coverage; leave named-target acceptance
   pending until reviewed.
3. Start with fresh Live preferences, no previous MARBLS media or cache,
   and no copied User Library or preferences from the original environment.
   Record how this was established. Merely opening a new Set does not qualify.
4. Copy only the staged candidate and generated fixtures into the environment.
   Configure Live's plug-in scan to expose only that MARBLS candidate.
   Where available, disable system VST3 folders and Audio Units and use a dedicated
   custom VST3 directory. If the host cannot isolate scanning this way, document
   the installed/scanned plug-ins and resolve isolation before claiming a pass;
   do not move or delete system plug-ins from the production installation.
5. Verify the executable hash against the inventory before loading. On macOS:

   ```sh
   shasum -a 256 "/absolute/test/path/MARBLS.vst3/Contents/MacOS/MARBLS"
   ```

6. Record the loaded plug-in location, Live/macOS versions, architecture, machine,
   audio device/driver, sample rate, buffer size, date, operator and listener.
   Use 48 kHz and record the actual buffer setting. Verify the editor opens and
   MIDI notes 36/38/42 trigger the intended enabled lanes.
7. Create `T075-evidence/` with `environment.txt`, `trial-01/` through `trial-10/`,
   and `failure-cases/`. Inventory files before testing. Retain screenshots or a
   screen recording for state changes and export settings.

## 2. External-reference recall control

In an isolated one-track Set, import an owned fixture, set region/slices, capture,
and then change a working control (for example transpose from 0 to +7).
Save `external-baseline.als` and export a baseline. Record External reference and
Capture Available. Quit Live normally, reopen the Set and start playback as soon
as the host permits. Record waveform, working controls, capture and sound.

Import and ordinary Set save must not create permanent audio copies. Compare the
before/after file inventories; distinguish Live metadata from copied sample media.
Retain a rendered recall comparison and listener observations.

## 3. Ten portable trials

Use a new owned source, Set and preset destination for each row. The following are
suggested values, not observations. Record the actual accepted values. Keep the
same MIDI clip or host transport timeline across comparisons within each trial.
Set capture transpose to 0, capture, then apply the listed working transpose.

| Trial | Source | Region (frames) | Slices | Working transpose | Direction | Clock |
|---|---|---|---:|---:|---|---|
| 01 | int32 | 0–3000 | 4 | +7 | Forward | MIDI |
| 02 | float32 | 0–3000 | 8 | −5 | Reverse | MIDI |
| 03 | int32 | 0–3000 | 16 | +12 | Forward | MIDI |
| 04 | float32 | 0–3000 | 32 | −12 | Reverse | MIDI |
| 05 | int32 | 0–3000 | 64 | +3 | Forward | MIDI |
| 06 | float32 | 300–2700 | 4 | +7 | Reverse | Host |
| 07 | int32 | 300–2700 | 8 | −5 | Forward | Host |
| 08 | float32 | 300–2700 | 16 | +12 | Reverse | Host |
| 09 | int32 | 300–2700 | 32 | −12 | Forward | Host |
| 10 | float32 | 300–2700 | 64 | +3 | Reverse | Host |

Also vary lane level, length, and Rhythm/X memory across rows; record captured and
working values separately. Use Repeatable restart for reproducible comparisons.
For Host clock trials, begin at the same transport position and tempo.

For **each** trial:

1. Save the baseline Set and render its working sound. Save a separate Reset-to-
   Capture control Set/render, then reopen the working baseline for portable save.
2. Select **Media → Save portable preset...** and save a new `.marbls` file. Record
   success and hash the file. Save another Set checkpoint: saving the preset must
   preserve the instance's current reference, controls and full capture.
3. Close the source instance. Move only the owned source copy out of its saved path.
   For strongest isolation, transfer only the `.marbls` and a MIDI-only test Set to
   the fresh environment; do not transfer original source paths or sample caches.
4. Create a fresh plug-in instance and use **Media → Load portable preset...**.
   Record Portable reference, waveform, region/slices, working controls and Capture
   Available. Render and listen; compare with the working baseline.
5. Save the recovered Set, quit Live and reopen it with the original still absent.
   Start playback immediately when reopening completes. Do not import again, add
   an arbitrary wait, or use a warm-up playback to hide restoration delays. Record
   whether opening notes are missing. Render the same range/settings and compare.
6. Reset to Capture. Verify the captured controls and sound against the separate
   Reset baseline; save the result. Record listening observations explicitly.
7. Check original/master hashes, output inventory and the saved portable reference.
   Retain every Set, preset, WAV and observation; never overwrite a failed attempt.

## 4. Export and comparison requirements

Use a fixed four-quarter-note range at 120 BPM (two seconds) unless a case needs a
longer declared range. Export Selected Tracks Only, stereo WAV, 48 kHz, 32-bit float,
No Dither. Disable normalization, mono conversion, loop rendering, return/main
effects, MP3 and analysis-file creation. Capture the actual settings.

Baseline and recovered exports must have equal lengths and channel layout, finite
samples and maximum absolute error ≤1e-5. Use only the declared fixed alignment;
no alignment search or fitted gain. Silence is expected only for missing/changed
media cases. An audible baseline must have nonzero output.

A developer should inspect saved ProcessorState with the existing state-codec
helpers and compare sample/provenance, reference, geometry/slices, controls and
**entire capture**, not just screenshots. Runtime counters/working generator state
must be reported separately; do not call all state identical merely because audio
matches. Retain decision/timing evidence where available. Export comparisons alone
do not establish immediate real-time readiness or replace listening.

## 5. Additional required cases

Use separate owned copies and checkpoints, preserving a known-good control.

| Case | Human action | Required observation/evidence |
|---|---|---|
| Pending Capture ordering | While running, request Capture, observe Pending, save that pending state, then make an accepted working edit; record ordering and reopen | Pending intent captured by saved state, action completes once, later edit retained as applicable to the saved checkpoint; if Pending cannot be observed/verified, leave pending |
| Missing external source | Close, move owned source aside, reopen | Missing Sample, exact silence, retained controls/geometry/capture |
| Changed external source | Close, alter an owned copy using a prepared mutation fixture, reopen | Changed Sample, exact silence, retained patch |
| Wrong/matching relink | Try wrong audio, then the matching preserved copy | Wrong identity rejected without patch loss; matching identity restores baseline sound |
| Replace | Explicitly replace with different owned audio | New source accepted and old capture invalidated |
| Corrupt portable preset | Load separately truncated/corrupt `.marbls` copies | Visible failure; prior valid patch and sound survive |
| Corrupt host state | Have a developer prepare malformed ProcessorState in a disposable Set through the documented codec/harness, then load natively | Observed host/plug-in result and preserved valid control; malformed Live XML alone is not a plug-in-state test |
| Cancel | Cancel chooser; separately cancel an observed active portable operation | Old patch/reference retained, no unintended permanent output |
| Existing preset | Save over an owned existing destination; first decline Replace file, then explicitly accept | Decline preserves old hash; accept changes only reviewed destination; record backup warnings |
| Disk full | Use a bounded disposable test volume, never the main volume | Visible failure, old patch/reference/file preserved; inventory partial files and cleanup |
| Interrupted write | Developer assists with a bounded observer or disposable-volume interruption during an observed write | Record exact interruption stage/mechanism, retained old patch/file and cleanup/orphans; no crash/power-loss claim unless actually tested |

Do not improvise corrupt-state bytes, terminate unrelated processes, or fill a
production disk. If a fixture or safe interruption mechanism is unavailable,
record that row PENDING and return it for developer assistance.

## 6. Evidence to return and acceptance

For each row return:

- Candidate identity and environment reference; source/preset/Set hashes and paths.
- Captured and working controls, media identity/storage, region and slices.
- Native observations/screenshots, action order, readiness and any error text.
- Baseline/recovered/Reset WAVs, export settings and comparison report.
- Listener name and observations about silence, clicks, level changes and differences.
- Source absence proof, before/after inventory, failure cleanup and limitations.

Use PASS, FAIL, PENDING or BLOCKED per row with a reason. A preparation step is not
a pass. T075 remains unchecked until all ten trials, external recall, pending-action
ordering, recovery/failure cases and clean-environment evidence are reviewed.
Native Collect All and Save is outside this walkthrough. Offline/freeze parity,
performance and final release qualification remain separate tasks.

## Current handoff — 2026-12-08

The existing account and production setup were not modified. A candidate/fixture
copy was staged in `/Users/Shared/MalevolentMucs-Qualification-20261208/`; no test account
was created. The last saved native Set remains `collection-interrupted.als` in the
owned T076 failure-test project. Ten owned fixture directories and a planning-only
JSON exist under `build/native-portable-trials-20261208/`; their absolute paths must
be regenerated or recorded anew when transferring to another environment.

The staged files are disposable qualification copies, but keep them until evidence
review is complete. No cleanup of accounts, shared staging or production files is
part of this handoff.
