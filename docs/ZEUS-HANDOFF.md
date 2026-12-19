# MARBLS Windows handoff

See the [Mac reverse-transfer record](MAC-ZEUS-QUALIFICATION.md) for candidate 44ea49d.
The [Mac recovery and timing rerun](MAC-RECOVERY-TIMING.md) covers the
subsequent local changes. The Windows results below predate those changes.

Start with [Windows build, installation and release instructions](WINDOWS.md).
The first local Windows 11 x64 Release build passed all 12 CTest cases, including
the SDK validator, ten synthetic replay passes, library relocation, collection,
confirmed overwrite and forced rollback. StatePathProbe also built separately.
The rebuilt candidate passed both native comparison runs below. GitHub CI remains unverified.

## Rebuilt candidate on Zeus

Live Suite 12.4.17 loaded the per-user module with verified SHA-256
`5431a267488b5ab70300e1674ef49cdfde9a58ba606094188b3706da5342f7a5`.
All 13 Windows CTest cases and the ten-pass Mac replay comparison passed.

| Windows load and playback | 48 kHz stereo float32 exports against the Mac kit |
| --- | --- |
| Unmodified Mac Sets at 44.1 kHz with the [copied project explicitly selected](WINDOWS.md#move-a-project) via PowerShell | Control and six stems exact |
| Windows Save As copies reopened at 48 kHz after clearing the preference | Control and six stems exact |

Each run used Selected Tracks Only from 1.1.1 for 16 bars at 120 BPM with
4096 output frames, no normalization, dither, loop, mono, analysis, return/Main
effects or additional encoders. All seven instances produced signal before
opening any editor. The comparator found zero peak error for all 14 files
without shifting audio or changing gain. The original Sets and collected files
still matched their manifest after testing.

Live now gets eight samples of total latency at both 44.1 and 48 kHz.
The bridge retains its native delay and the adapter adds one frame at 44.1.
For isolated interior Output points, the Live adapter reconstructs the
implicit left endpoint within a 128-frame partition. A full-block ramp
started some changes early, while treating all such changes as steps lost
interpolation between boundaries. Explicit curves and block-end points use
the existing VST3 interpolation. Other hosts keep the generic behavior.

## Additional Zeus qualification on 44ea49d

Windows Live 12.4.17 ran ten consecutive Repeatable exports of each saved
Windows return Set. Test copies changed only the stored editor position before
export. The device was at 44.1 kHz with 4096 output frames. Each pass used
the 16-bar export settings above. **All 70 files matched the Mac 12.2.7 PCM
exactly**, including the automated WAV drums. These were repeated renders
within one load per Set. They do not establish automatic transfer, matching
host versions, ten independent reloads or the reverse direction.

| Windows check | Observation |
| --- | --- |
| Freeze | At 48 kHz, frozen and unfrozen 16-bar control exports both matched the Mac control exactly. Real-time parity remains open. |
| Rate changes | With the unfrozen Set open, playback produced signal after switching to 96 kHz and back to 44.1 kHz. Original 8192 input and 4096 output frames restored. |
| Native editor | Capture, change Rate from 0 to 30, then Reset restored 0 in Live and MARBLS. Imported a four-second stereo FLAC through Import, captured again, saved and reopened. Signal preceded editor interaction. The editor showed the file, 16 slices and an available capture. |
| Cross-drive recovery | Opened an unmodified copy of the Mac Six Formats Set on D: after explicitly selecting that project. All six meters showed signal before opening any editor. All six exports matched the Mac PCM exactly. The preference was cleared. |
| Project media | In separate loads, removing WAV A or substituting WAV B silenced only WAV A. Restoring the original restored all six tracks. Six reopened Windows-origin stems matched the initial exports exactly. |
| Host controls | Device Activator muted and restored one instance. The 16-bar loop wrapped. Two Fresh exports differed. MIDI note 38 at beat offset 2 gave first nonzero audio at frame 48001 at 48 kHz. |
| StatePathProbe | Save, restore after moving and Save As provided no project path. The temporary probe was removed. Live Collect All and Save left all six external inputs outside the project. Use MARBLS collection. |

### Library relocation

A helper using the candidate import service saved settings and complete
presets, confirmed replacement of the complete preset and loaded it into
a second instance. The original library was made unavailable. Live loaded
a prepared Set with the nested WAV, the complete preset and four collected
controls. The disposable library preference was set outside the editor.

- Disconnected or configured folder unavailable, both library tracks were
  silent and the four collected tracks played. Folder renaming simulated
  unavailability. No physical drive was disconnected.
- A wrong WAV at the expected location and the correct same-named WAV
  elsewhere left the direct track silent. The intact complete preset played.
- With the relocated library, both 16-bar exports matched the Windows WAV A
  reference exactly. After native Save As, restoring the unavailable folder
  and reopening brought back both tracks. The test preference was cleared.

### Reverse kit and open work

Use the separate MARBLS-Zeus-to-Mac-v2.zip and follow its README. Verify
SHA256SUMS before copying projects. It includes the Git bundle for 44ea49d,
the fresh Windows replay, Windows-origin and return Sets, a separate test
library and Library Recall.als, plus export hashes and comparisons. Keep the
older Mac reference kit intact. Use matching Live 12.4.17 for qualification.

The Windows editor border drag left the dimensions unchanged. Automation
lost the floating menus before confirming preset actions or project recovery.
Verify resize, display scaling, folder selection and drop, editor preset
save/load/overwrite, Live VST3 preset and Rack recall manually. Independent
listening, full musical decision and event timing evidence, and matched
two-way runs remain open. Realtek MME/DirectX clamped 128 to 256 output
frames. The one- and four-instance 30-minute tests still need 48 kHz at
128 frames and complete callback records. No release verdict is implied.

## Original build and replay baseline

Zeus used Windows build 22631.6199, Ryzen 7 7800X3D, clang-cl 20.1.8,
MSVC 14.44.35207, Windows SDK 10.0.22621.0, CMake 4.2.3 and Ninja 1.13.2.
The installed VS 2026 headers require a newer Clang. Use the VS 2022 toolset.
The untagged build used 3bcd5c3 with Windows fixes for SDK atomics, HarfBuzz
NaN initialization, sinc verification during regeneration and preset replacement.
The module SHA-256 was
`e37d1de13ae20b34479c9af27eb916b9c6ae3ecaa5cb504c557772eabf4eeb2c`.

The Mac kit passed all 25 SHA-256 checks. The Windows and Mac replay files
were byte-identical (SHA-256
`76f95047655c01e2d9a7c12a3903e00d959797a3f1439fc37ab5ac9f499a4b38`).
All ten Windows passes matched the Mac reference, with 512 decisions and
1,536,000 stereo frames per pass. The transfer harness passed separately for
the five supported direct inputs and all six collected files, including the
WAV collected from M4A. The harness now checks that PCM AIFF stays AIFF.
These runs did not load the Sets in Live or compare native exports.

## Original candidate failures before the fixes

Live Suite 12.4.17 loaded the module above from the per-user VST3 folder.
The loaded path and hash were verified. Live used MME/DirectX with Realtek
Speakers DX, 8192 input frames and 4096 output frames. The reference host
was Live 12.2.7 on Mac. These runs do not qualify a release.

Both copied Sets opened silently before editor interaction. All six track
peaks remained at negative infinity through the full arrangement. The control
editor reported Missing Sample. A separate copy with a relocated editor window
exposed the Media menu, but automation could not verify the folder chooser.

For an independent recovery test, a local helper decoded each saved state,
called ImportService::requestProjectFolder on the working project, checked
sample identity, controls, capture, geometry, provenance and media, then
encoded the original state with only the verified root hint changed. Live
played the control and all six recovered tracks. After Live saved a separate
Zeus Six Formats Set, all six tracks played on reopen with editors closed.
This tests recovered playback, not automatic transfer or editor recovery.

Selected Tracks Only exports used 1.1.1, 16.0.0, 120 BPM, stereo 48 kHz
float32 WAV, no processing or dither. No alignment or gain changes were made.

| Load and export conditions | Result against Mac |
| --- | --- |
| Control loaded at 44.1 kHz, exported at 48 kHz | Peak error 0.1460091062 |
| Six tracks loaded at 44.1 kHz, device changed to 48 kHz before export | All six failed |
| Sets opened with device already at 48 kHz | Control and five stems exact. Automated WAV drums failed at 0.00007753446698 |
| Six stems at 48 kHz with output buffer changed to 256 | Five exact. WAV drums failed at 0.00007753074169 |

Both automation maxima occurred at zero-based frame 1923, right channel.
The limit is 0.00001. Preserve these failed runs separately from the rebuilt
candidate results above.

## Mac reference kit

Copy `build/mac-transfer/MARBLS-Zeus-References.zip` separately from the Mac.
Generated media and runs stay outside Git. Extract to a short path such as
`C:\MARBLS-Test`. Keep the extracted originals unchanged. From PowerShell in
the repository, verify the kit and compare the synthetic replay after building.

```powershell
$kit = 'C:\MARBLS-Test'
Get-Content "$kit\SHA256SUMS" | ForEach-Object {
    $digest, $name = $_ -split '  ', 2
    if ((Get-FileHash -LiteralPath (Join-Path $kit $name) -ErrorAction Stop).Hash -ne $digest) {
        throw "Mismatch in $name"
    }
}
.\build\windows-x64\tests\platform_replay_tests.exe --compare "$kit\replay-mac.bin"
if ($LASTEXITCODE) { throw 'Replay failed' }
```

The Mac baseline uses Live Suite 12.2.7, MARBLS 0.1.0, processor
`DEC67F85-C62E-4A2A-AE8A-10AF3EF67D81`. The installed Apple Silicon executable
SHA-256 was `c33e8c7d261ee7812c34497b75327b160f17b17d2f9668c275aa536f4c7aab26`.
The kit contains two Sets saved by Live, six synthetic clips collected via the MARBLS
SDK service, seven Live exports, a separate engine replay and original test inputs.
The collected files are five WAVs and one AIFF. The six track names describe the
**input** format. Test direct Windows imports separately with `Inputs`. M4A only
needs to play via its collected WAV.

## First Live run

1. Use a working copy of the entire `Transfer Project` on another path. Start with
   `WAV Control.als`, then `Six Formats.als`. Confirm Live loaded the built VST3.
   Record whether each instance plays **before** touching the editor. A silent
   track, prompt or relink counts as a failure of automatic transfer.
2. For missing media choose **Media → Select Project Folder** in each affected
   MARBLS instance. Choose the copied project root containing `Samples`. Wait for
   verification, save under a new name, unload and reopen. Check all six tracks
   and Output automation on WAV drums. Keep the original inputs unavailable.
3. Export Selected Tracks Only from 1.1.1 for 16.0.0 at 120 BPM, 48 kHz, stereo
   float32 WAV. Disable normalization, dither, loop rendering, mono, return/Main
   effects and encoding to other formats. For the control select the WAV drums
   track and name the export `Control.wav`. For the ensemble select all six MIDI
   **track headers** and use the basename `Stems`. Verify six separate files.
4. Put the seven files in a new folder per pass. Run the command below. Inspect
   any discrepancy without aligning, trimming or adjusting gain. Keep listening,
   event timing and audio results separate. The script checks PCM only.
5. Follow the full [manual release checklist](WINDOWS.md#validate-a-numbered-candidate-before-tagging-final)
   including ten passes, missing and changed media, timing, and the reverse trip.
   Create a fresh Windows-originated Set with MARBLS collection for the return
   test. Send back its complete project, exports, build identity, observations and
   a fresh replay from `platform_replay_tests.exe --write` for Mac verification.

```powershell
$pass = 'C:\MARBLS-Test\Pass01'
$refs = @(Get-ChildItem "$kit\References" -Filter *.wav)
if ($refs.Count -ne 7) { throw 'Expected seven Mac references' }
foreach ($ref in $refs) {
    python scripts/compare-live-renders.py $ref.FullName (Join-Path $pass $ref.Name)
    if ($LASTEXITCODE) { throw "Check $($ref.Name)" }
}
```

## Known Mac behavior

The control and five stems matched exactly after reopening. The automated WAV
drums stem differed by at most 7.451e-9 full scale. With the original sample
directory offline, the copied control rendered 1,536,000 silent stereo frames.
After the SDK invoked the plugin's project-folder recovery for the seven saved
states, Live exported all seven within the same bound. The floating editor
folder chooser remains unverified. These are Mac-only comparisons.

The pinned VST3 SDK describes an optional preset file path in
`pluginterfaces/vst/ivstattributes.h` and `vstpresetkeys.h`. The Mac probe saw
no stream attributes in Live. Host identity, track metadata and transport data
provide no reliable Set root in these interfaces. Live's own Collect All and Save
also left the external WAV outside the project. The Windows probe also
received no project path. Do not infer a root from the working directory
or a matching project name. MARBLS collection preserves the samples, but a moved
Set can still need explicit folder selection.

The [later Mac build](MAC-RECOVERY-TIMING.md) waits for Live to assign
a local Set URL to its window. For missing collected references it then
tries the Set's parent directory and verifies the media. This fallback
is specific to macOS Live and does not change Windows project selection.

## Library checks on the Mac

The original reference ZIP predates library integration. Keep those Sets as
project-only controls. Use a fresh, disposable library on each OS to test the
new feature. Connect it in MARBLS, import a nested WAV, save both preset types
and load the complete preset in another instance. Save the Set, copy the
library separately and configure the other machine before opening the Set.
Make the original files unavailable. Verify both instances without opening
the editor, then compare renders. Test a wrong file at the same relative path,
a duplicate filename elsewhere, an offline drive and disconnect. No unrelated
file should play. Confirm that a collected Set needs no personal library.
Test Live's VST3 preset and Instrument Rack recall separately from MARBLS files.
