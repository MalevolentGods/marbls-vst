# Mac reverse transfer, 2026-12-19

**Release held.** Detached candidate `44ea49de07ea1bb4fc4fd7d95049852cf79a86d3`,
MARBLS 0.1.0, Apple M2 Pro, arm64 macOS 26.6.2 (25G83).
See the [Zeus handoff](ZEUS-HANDOFF.md) for the Windows baseline.
Private evidence is under `build/zeus-mac-v2/evidence/`. Keep this directory,
the detached source worktree and the extracted kit in place. The separate
`live/` directory beside them contains the working copies and recovered
Sets. Native records are in `build/zeus-mac-v2/native/`.

The [recovery and timing follow-up](MAC-RECOVERY-TIMING.md) records a later
local build. The results below remain the baseline for `44ea49d`.

## Integrity and identity

- ZIP SHA-256 `3a7f5a76cddd6561de5a7d7a52ec9ea05f56636f422b85c86fcce9bcbeb300a8`
  matched both local copies. No independent checksum sidecar was found.
  ZIP CRC checks passed. All 51 payload files passed SHA256SUMS before and
  after testing. The Git bundle verified against its required parent.
- Release executable SHA-256
  `4e76b9859910e88e0eb5f4e7be9b733f477375aad096d5904545fa679aa7d4de`.
  Strict codesign verification passed. The SDK loaded this local bundle.
- Existing system MARBLS executable SHA-256
  `1501fb594ca1b4a25006c660c73510b98c68cb108303f67fe515d4173f01797d`.
  The original bundle was backed up and verified before temporary staging.
  Live 12.4.17 PID 32487 mapped the system executable at inode 167048404.
  The executable hash matched the Release candidate. The log identified
  Malevolent Gods MARBLS 0.1.0, processor DEC67F85-C62E-4A2A-AE8A-10AF3EF67D81.
  See installed.log and loaded.log in the native directory.

## Automated checks

**All 88 Release tests passed** in the full unsandboxed rerun with Apple
codec services available (release03.log). Coverage included VST3 automation,
MIDI, capture, preset handling, Cocoa views and offline parity.

The initial make test-release run lacked ignored generated media. A separate
copy of the existing fixture corpus passed 971 manifest file and oracle hash
checks. The sandboxed retry failed four tests involving AudioToolbox or
resource boundaries. Preserve release.log and release02.log for diagnosis.

The ten 16-bar engine comparisons against replay-windows.bin passed with
512 decisions and 1,536,000 stereo frames per pass. The fresh Mac replay was
byte-identical to Zeus, SHA-256
`76f95047655c01e2d9a7c12a3903e00d959797a3f1439fc37ab5ac9f499a4b38`.
The kit comparator's reader accepted all 13 supplied WAV references.
No comparison files were transformed or tolerances changed.

### Saved states and SDK playback

The external probe decoded each ProcessorState from the four 12.4.17 Sets.
It checked media identity, provenance, controls and capture during recovery.
For project states it called requestProjectFolder and encoded a separate state
with only the verified root hint changed. The library used an isolated test
home. Each SDK observation loaded the built VST3 in a fresh process for four
seconds at 48 kHz, 128 frames, 120 BPM. Signal means nonzero output.

| Set | Unmapped signal | Explicitly recovered project signal | Configured library signal |
| --- | --- | --- | --- |
| Zeus | 0/6 | 6/6 | — |
| Windows Control | 0/1 | 1/1 | — |
| Windows Six Formats | 0/6 | 6/6 | — |
| Library Recall | 0/6 | 4/4 | 2/2 |

Project selection via the worker and library configuration are recovery.
The injected project fallback in recovery03.log is a worker test only.
The Mac UI does not expose the Windows remembered project preference.
These SDK checks alone do not establish editor selection, automatic Live recovery or Live Save As. See the separate native observations below.

On a disposable moved project, missing WAV A and WAV B substituted for WAV A
each silenced only A. Restoring A brought back all six. With the nested WAV
replaced and the correct duplicate elsewhere, Direct was silent and Portable
played. Renaming the library silenced both. See sdk02.log and project.log.
The first worker negative control used the collected MP3 as replacement.
The repeat used WAV B. Both attempts are retained.

## Native Live 12.4.17

The user installed Suite 12.4.17 (build 2026-11-19_19ef3b958b), matching
Zeus. The first launch loaded six devices, then Live restarted before meter
observation. All observations below start with a fresh load. Playback used
CoreAudio, Scarlett 18i8 USB, 44.1 kHz and 128 frames. Zeus used Realtek
MME/DirectX at 4096 output frames. The export format and host version match.
Device block sizes differ.

### Transfer and recovery

| Original Set | Pre-editor signal | Recovery and independent reopen |
| --- | --- | --- |
| Zeus | 0 of 6 | 6 of 6 in macorigin.als |
| Windows Control | 0 of 1 | 1 of 1 in maccontrol.als |
| Windows Six Formats | 0 of 6 | 6 of 6 in macsix.als |
| Library Recall | Direct and Portable only | 6 of 6 in maclibrary.als |

**Automatic project recovery failed for all 17 collected references.**
Live showed negative infinity on those tracks during playback. The editor
reported Missing Sample. In each instance Media → Select Project Folder
recovered the sample. The test saved new Sets, unloaded them and played the
reopened Sets before opening any editor. Live created nested project
directories for the return Sets. Their states retain the selected Return
Project root. The two library tracks used a separately configured test root
before loading. The MARBLS preference was configured outside the editor.

The saved Six Formats WAV drums automation retained its Output target (514)
and all six FloatEvents, including the pre-zero point. At beats 0, 16, 32,
48 and 64 the levels are −12, −24, −12, −20 and −12 dB. See saved.log.

### Native audio

Each trial loaded a different Set between passes and selected the MIDI
track headers. Live exported Selected Tracks Only from 1.1.1 for 16.0.0
at 120 BPM, 4/4, stereo 48 kHz 32-bit float WAV. Return/Main effects, loop,
mono, normalization, analysis files, dither and other encoders were off.
See configured.ax for the first origin pass and the per-pass confirmed.ax
records thereafter. The kit checker ran on new export folders with no
alignment, trimming, gain adjustment or tolerance change. The .compare and
.hashes files precede storage deduplication. Byte-verified APFS clones
share unchanged blocks and retain each export's exact header and PCM.

**All 190 files passed the supplied checker.** Live logged ten independent
loads of each of the four recovered Sets. Each track had identical exported
PCM across its ten loads. The independent audit rechecked each file hash
and export settings. See series-host.log, audit.log and differences.log.

| Set | Exports | Exact against Zeus | Within limit with nonzero error |
| --- | ---: | ---: | ---: |
| Zeus | 60 | 50 | 10 |
| Windows Control | 10 | 10 | 0 |
| Windows Six Formats | 60 | 60 | 0 |
| Library Recall | 60 | 50 | 10 |

The Zeus MP3 track in both origin and library has three 128-frame intervals
where the Mac emitted zeros and Zeus emitted low-level audio. Zero-based
inclusive ranges are 120056–120183, 216056–216183 and 1464056–1464183.
Peak error is 0.000008373611308, below 0.00001. The source is the collected
WAV. The intervals alone do not identify the cause. See differences.log.

### Additional host checks

- On separate loads, missing WAV A and substituting WAV B for A silenced
  only A. With the correct duplicate elsewhere, a wrong nested WAV silenced
  only Direct. Renaming the library silenced Direct and Portable. Restoring
  each copy brought back all six tracks. This simulated unavailability by
  renaming a folder. No physical drive was disconnected. See negative.log.
- The Control clip contained a single MIDI note 38 at beat offset 2, velocity
  127. Switching Trigger Source to MIDI with Repeatable gave first nonzero
  audio at frame 48001 versus 48000 expected at 48 kHz. This checks one
  onset only. Two non-silent Fresh exports differed. See midi.log and fresh.log.
- Capture retained Rate 0. A drag changed it to 27.50 and Reset restored 0.
  A border drag changed the editor content from 1000 × 760 to 1090 × 820.
  Reopening returned to 1000 × 760. The editor opened at Live zoom 100%
  and 125% with unchanged dimensions on the single 1× screen. Zoom was
  restored. Cross-density scaling remains unverified.
- The editor saved and loaded zeustest.marbls-settings and zeusaudio.marbls
  in the test library. Confirmed replacement changed the complete preset's
  inode. The loaded editor identified its portable reference. See presets.log,
  overwrite-ok.ax, zeustest-loaded.ax and zeusaudio-loaded.ax. The first
  script stopped after settings recall when the button label changed. The
  subsequent complete preset recall succeeded.
- At 48 kHz, frozen and unfrozen Control exports both matched the original
  Windows reference exactly. See freeze.log and frozen-proof.ax. These
  exports do not establish real-time audio parity.

## Listening

No independent listening verdict. PCM comparisons cannot supply it.

## Timing

The external T092 probe was rebuilt against the detached Release bundle.
All four short direct-versus-probe renders matched byte for byte and the
SDK validator passed 47 tests. Short overhead checks cannot qualify sustained
performance. See the native timing directory.


**Both sustained runs failed** the strict quarter-block deadline. Live 12.4.17
used 48 kHz, 128 frames and 120 BPM. The external host recorded actual
128-frame processing calls. The independent Scarlett CoreAudio observer
reported a device buffer of 512 throughout, as in the previous local setup.
The observer and plug-in measurements describe different scopes. All nonzero
calls were checked with the exact deadline of 16,000 ticks at 125/3 ns
per tick. Equality fails. The figures below include the full external call.

| Workload | Playback callbacks per instance | Playback misses | Idle misses | Longest playback call |
| --- | ---: | ---: | ---: | ---: |
| One | 688,215 | 3 | 1 | 4,351.875 µs |
| Four | 675,310 | 1 | 4 | 1,177.333 µs |

- The pilot stopped after a partial record read during a concurrent flush.
  The revised reader samples the last whole record. The full one-instance
  run reached 24 voices. Three misses occurred between 1576.413 and
  1576.518 seconds. One exceeded the entire block. The route monitor
  covered the requested 30 minutes with zero overload notifications.
  The stop shortcut failed when Live lost focus. A targeted Stop action
  ended playback at 1835.24 seconds. The route log ends 0.662 seconds
  after the requested window, so the extra playback lacks route coverage.
  The final, fully drained trace includes a fourth miss while idle.
  See timing/single02/analysis.log and full.json, plus the raw trace
  prefix 35731-39873608558684 under timing/traces.
- All four instances reached 24 voices and each saw 15,000 automation
  blocks. One switched sample slots as requested. That instance logged
  14 silent blocks. The passive listener reported zero overloads. The
  four idle misses coincided at startup. Instance three missed during
  playback at 256.032 seconds. The test Set prompted to save the sample
  replacement after Stop. Discarding that test edit allowed the final
  drain. One stopped snapshot lagged its final count by one entry.
  All four final reports reconciled at 684,334 records each with no
  losses or invalid entries. See timing/four02/summary.json, misses.log
  and observations.log. No causal attribution or dropout clearance is
  inferred from the absence of CoreAudio notifications.

## Restoration and outstanding gates

Live exited cleanly. The original system bundle was restored and checked
against its backup and SHA-256. The temporary probe was withdrawn. The
prior absence of the MARBLS library preference was restored. Live returned
to 44.1 kHz, 128 frames and 100% zoom. The original export options were
reselected in the dialog. All 51 kit entries and the 21 original files in
the working copies verified again. See restoration.log, manifest-final.log
and live-originals.log. Private evidence and test audio stay outside Git.

Hold publication. The [later Mac build](MAC-RECOVERY-TIMING.md) passed
the two affected deadline checks and automatic recovery.
Full native decisions and event timing, independent listening, host VST3 preset
and Rack recall, cross-density display testing, matched two-way trials and
the missing independent ZIP digest remain open. Zeus's historical consecutive
renders do not count as independent reloads. No tag or release was created.
