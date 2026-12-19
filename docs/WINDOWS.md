# MARBLS on Windows 11 x64

This is a development target for Ableton Live 12. Native Windows scanning, playback,
project transfer, listening and sustained performance need qualification on Zeus.
Use an isolated Set and keep your originals.

See the [Zeus handoff](ZEUS-HANDOFF.md) for the Mac reference kit and comparison commands.

## Install a candidate

1. Check the ZIP against the SHA-256 file from the same release. Save work and close Live.
2. Extract the ZIP and copy the **whole MARBLS.vst3 folder** into
   `C:\Program Files\Common Files\VST3`. Preserve any previous version outside the scan path.
   Keep only one copy in scanned locations. The module belongs at
   `MARBLS.vst3\Contents\x86_64-win\MARBLS.vst3`.
3. Open Live 12, enable the VST3 system folder in Plug-Ins settings and rescan.
   Load MARBLS on a new MIDI track. Compare the installed module's SHA-256 with
   the build manifest using PowerShell's `Get-FileHash`.
4. User presets live under `%APPDATA%\Malevolent Gods\MARBLS\Presets\User`.
   Windows imports target WAV, AIFF/AIFF-C, FLAC, Ogg Vorbis and MP3. For M4A or
   AAC, collect on the Mac before moving the project.

## Optional Ableton User Library

See [library setup and sharing](../README.md#use-abletons-user-library).
On Windows MARBLS offers the system Documents folder’s `Ableton\User Library`
if present. Choose the actual root for custom or external libraries. A local
preference in `%APPDATA%\Malevolent Gods\MARBLS\ableton-library.txt` stores the path.
Use a local drive letter. The default User presets remain separate.

## Move a project

Use matching Live 12 and MARBLS versions. For every instance with external audio,
choose **Media → Collect Sample Into Project** and select the project root.
Wait for success, save the Set and copy the entire project including `Samples/MARBLS`.
Collect older compressed audio references again on the source machine with this
build. It writes the loaded samples as lossless WAV, keeping the original recording
intact. Ordinary saves can still reference external files.

Live 12.2.7 on Mac and 12.4.17 on Windows left MARBLS-only external files
outside the project during **Collect All and Save**. On both systems the
diagnostic VST3 received no project path on save or reopen. A moved project may open
with a missing sample. Windows can use one explicitly selected fallback project
for all instances. Before opening a transferred Set, run this from the repository
in PowerShell, substituting the copied folder containing `Samples\MARBLS`.

~~~powershell
.\scripts\Set-MarblsProject.ps1 'D:\Music\Transfer Project'
~~~

Alternatively, drop the project folder onto a missing MARBLS instance or use
**Media → Select Project Folder**. After verification choose **Media → Remember
Selected Project Folder for Reopen**, then reopen the Set to recover the other
instances. Preserve any unsaved edits first. Save the recovered Set under a new
name. The saved instances retain the verified root and relative paths.

Use **Media → Forget Remembered Project Folder** or
`.\scripts\Set-MarblsProject.ps1 -Clear` to remove the fallback. The preference
is local to the account at `%APPDATA%\Malevolent Gods\MARBLS\project-folder.txt`.
The worker tries the saved path first, never searches by name and only uses the
fallback for unavailable project paths. It verifies the stored file digest and
decoded sample identity before accepting media. An existing changed recording
at the saved path stays silent. External samples and User Library mappings are
separate. Live does not need to supply the Set path for this workflow.

## Build from source on Windows

Use an x64 VS 2022 developer command prompt with the C++ build tools, a Windows SDK,
LLVM clang-cl 20.1.8, CMake 3.27.6 or newer, Ninja and Python 3.11 or newer.
The [Windows 2022 runner inventory](https://github.com/actions/runner-images/blob/main/images/windows/Windows2022-Readme.md)
lists the tools for the release workflow. Preserve LF line endings when cloning
with `git -c core.autocrlf=false clone`. Use a short local path. From the source root run

~~~bat
set "PATH=%ProgramFiles%\LLVM\bin;%PATH%"
cmake --preset windows-x64
cmake --build --preset windows-x64
ctest --preset windows-x64
~~~

The build produces `build/windows-x64/MARBLS.vst3`. It never installs the plugin.
CTest includes the SDK validator and its self-test. Windows checks the committed
sinc coefficients against the manifest to avoid math library rounding differences.
macOS reproduces the table with the pinned tools.

Use the same commands for a preliminary build on Zeus over SSH in a separate checkout.
Live must run in the interactive desktop session. Keep build trees outside scan paths.
The separate `StatePathProbe` target is opt-in. Scan this probe, save a nested test Set,
close it, move the project and reopen with the editor closed. Inspect
`build/windows-x64/state-path.log` before and after Save As. Archive the log
privately and remove the probe from the scan path. Repeat the collection control
with the product and an external generated WAV.

## Validate a numbered candidate before tagging final

Keep separate records for automated results, native Live behavior, listening and timing.
Record the tag, Git commit, module SHA-256, OS, CPU, exact Live version, audio device,
driver, sample rate and block size. Preserve active Sets and unsaved work.

- On the Mac run the Release tests. For a synthetic reference, use
  `build/release/tests/platform_replay_tests --write build/replay.bin`.
  Copy that file outside plugin scan paths. On Zeus run
  `build\windows-x64\tests\platform_replay_tests.exe --compare C:\path\to\replay.bin`.
  Repeat in reverse with a new file. This exercises the generator, mapping, voices and
  output at 48 kHz and 120 BPM. It does not qualify the host.
- Install the draft ZIP on Zeus and verify the loaded module path and hash. Check
  editor open, resize, display scaling, import, preset save/load and overwrite,
  MIDI, playback, automation, transport, loops, bypass, multiple instances,
  save/reopen, missing media, export, freeze and audio device changes.
- Move a collected project between matching Live 12 builds in **both directions**.
  Include multiple instances, duplicate names, a changed drive, compressed sources
  and Mac M4A. Make the original project and library unavailable. Verify controls,
  slices, capture and automation. Record any prompt as recovery only. Test missing
  and altered media separately.
- Compare ten 16-bar Repeatable passes per direction at identical settings and start
  position. Require identical musical decisions including slice, pitch and direction,
  event differences at most one host sample and every stereo sample within 0.00001
  full scale. Use float32 exports without normalization, dither, gain fitting or
  time alignment. Check Fresh separately. Record listening verdicts separately.
- Run one and four instances separately for 30 minutes each at 48 kHz / 128 frames.
  Require complete timing records, every processing callback under one quarter of
  the block duration and no attributed dropouts.

## Release from a tag

The workflow builds Windows x64 and [macOS arm64](MACOS.md) in parallel.
Both jobs must succeed before GitHub creates a draft. Each tag produces
`MARBLS-Windows-<tag>.zip` and `MARBLS-macOS-arm64-<tag>.zip`.
The Mac build is ad hoc signed and has no notarization.

The maintainer increments N in `X.Y.Z-PRE.N`, starting at 1 for each base version.
The tag supplies the number. Use a fresh number for every new candidate.
The base version must agree in CMake, Commitizen, both factory classes and the Mac plist.
From the previous tagged version, run `cz bump --check-consistency --files-only`
once to prepare the next base version and changelog without creating a tag.
Review the changes and run `python3 scripts/windows-release.py check X.Y.Z-PRE.1`
with the intended tag before committing. Keep the numeric base unchanged across
numbered candidates and the final tag. The `-PRE.N` suffix belongs only on the tag.

| Example pushed tag | GitHub release | Windows download |
| --- | --- | --- |
| 0.2.0-PRE.1 | Draft | MARBLS-Windows-0.2.0-PRE.1.zip |
| 0.2.0-PRE.2 | Separate draft | MARBLS-Windows-0.2.0-PRE.2.zip |
| 0.2.0 | Automatically published | MARBLS-Windows-0.2.0.zip |

The maintainer checks Mac and Zeus results before pushing a final tag on the tested commit.
If the commit changes, test another numbered build. GitHub has no Zeus dependency or
approval step. The final tag starts a fresh build. The job attaches both ZIPs, one source
archive, two build manifests and combined checksums to a draft. It verifies remote asset digests
before publishing a final release. A mismatch or incomplete upload requires inspection.
Existing files are never overwritten. Do not reuse a tag for changed code.

After publication, verify the downloads and compare the installed VST3 file hashes
with the tested draft. If different, repeat native, listening and timing validation
on the published build and keep those results pending until then.
