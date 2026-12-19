# MARBLS Windows handoff

Start with [Windows build, installation and release instructions](WINDOWS.md).
The Windows 11 x64 clang-cl build, native Live 12 compatibility and GitHub-hosted
workflow still need their first end-to-end runs. Keep the first build local.
Use the same source revision on both machines and record any changes since the Mac run.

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
also left the external WAV outside the project. Repeat the probe on Zeus before
assuming the host supplies any path. Do not infer a root from the working directory
or a matching project name. MARBLS collection preserves the samples, but a moved
Set can still need explicit folder selection.

## Optional library checks on the next build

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
