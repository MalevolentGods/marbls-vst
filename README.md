# MARBLS

A generative sample instrument in development. Current source builds import
one recording and play editable slices through three lanes with reverse, repitch
and generative variation, with Capture, Reset, New Pattern, media recovery and MIDI
triggering. Use an isolated test Set: full native host and release qualification
remain pending. Recovery acceptance and its evidence limits are described below.
Installed binaries can differ from current source builds. Historical
native installations and their scope are recorded in
`tests/qualification/evidence/native/installation.json`; that record is not proof
that a later local installation has the same bytes.

[Windows 11 x64 build, installation and Live 12 tests](docs/WINDOWS.md)
are in development. Native Windows qualification is pending.

## Play the factory bank

Open **Presets** in the header of Explore or Details. Select a sound and start
the host transport. With no recording loaded, each choice brings up one of
four original demos. Once you import audio, all twelve sounds use your recording.

Wait for the menu to appear, then use the arrow keys and Return to choose a
sound. While MARBLS checks the User folder, it ignores early arrows and Return
so they cannot change a dial. Escape cancels opening the menu.

| Melodic textures | Evolving grooves | Glitch percussion |
| --- | --- | --- |
| Aurora | Pendulum | Switchback |
| Undertow | Ghost Choir | Stammer |
| Glass Garden | Loose Change | Fault Line |
| Afterimage | Sidewinder | Meltdown |

**A factory selection replaces manual cuts** inside the selected region. It
keeps your Output and Bypass settings. Use **Capture Pattern** before browsing
on your own recording, then **Reset to Capture** to get your edits back.
Changing the recording clears the previous Capture.

Try **Meltdown** on its breakbeat, reduce Slices from 64 to 32 and adjust
Transpose. Import a recording. The instrument keeps your control edits and
divides the whole new recording into 32 equal slices. Ordinary replacements
between your own recordings still start with 16 slices. Very short regions
can have fewer cuts.

## Save a User preset

Choose **Save preset…** in the preset dropdown and enter a name.

- Leave **Include sample** off to save a small `.marbls-settings` file. It
  applies the musical controls and equal slice count to your current region.
  Without your own audio it uses the saved demo or the chord by default.
- Turn **Include sample** on to save a complete `.marbls` file. Loading it
  replaces the recording and recalls the exact cuts and pattern. The file
  includes the entire playable recording, even if you selected a short region.
  Keep the file in place for Sets using it or collect the sample into the project.

Open **User** to choose a preset. **Settings** and **With audio** identify
the two kinds. **User → Show User folder…** opens
`~/Library/Audio/Presets/Malevolent Gods/MARBLS/User/`. Copy existing
`.marbls` or `.mmucs` presets there to include them next time you open the menu.
The **Media** commands still work with portable files elsewhere. Use a new name
to save a variation of a file currently in use.

## Use Ableton’s User Library

Open the preset dropdown and choose **Ableton User Library**. Enable the
suggested default folder if it matches Live, or choose **Choose User Library
folder…** and select the root shown in Live’s Library settings. Each computer
remembers its own location. MARBLS leaves Live’s preferences and the existing
**User** preset folder alone. **Disconnect library** forgets the location and
leaves all files in place.

- **Save to User Library…** writes settings or a complete sound under
  `Presets/MARBLS/`. Reopen the submenu to load it. Select **Include sample**
  when sharing a sound with its audio. Saving keeps the current Set’s existing
  recording reference. Load the saved sound to use the portable file.
- **Import sample…** starts in `Samples/MARBLS/`. MARBLS creates both folders
  when you connect. It never moves the original recording. Copy or sync the
  library separately between machines.
- New imports, relinks and portable files loaded from inside the connected
  library remember their relative location. If the original is unavailable,
  MARBLS checks the same path in the local library. Both file bytes and decoded
  audio must match. Missing or changed media stays silent. Reopen the Set after
  connecting the copied library. For an older absolute reference, relink the
  recording or reload the portable preset and save the Set.
- For collaborators, still use **Media → Collect Sample Into Project** for
  each instance and copy the entire project. Project media stays independent
  of this preference.

For [Live browser presets](https://www.ableton.com/en/manual/using-plug-ins/#plug-in-presets),
use Live’s Save Preset button on the VST3 device, or group MARBLS in an
Instrument Rack and save the Rack to include its mappings. Live manages those
presets. Open `.marbls` files from inside MARBLS. Saving a Live preset or Rack
does not guarantee that Live copied the recording.

## Upgrading a validation installation

MARBLS is the new name for MalevolentMucs. Both builds use the same VST3 class
IDs. Close Live and move the previous bundle outside all VST3 scan folders
before installing `MARBLS.vst3`. Keep the old bundle for rollback. Rescan in
Live and look under **Plug-Ins → Malevolent Gods → MARBLS**.

Keep existing validation projects and their media in place. MARBLS can still
read `.mmucs` presets and saved references under `Samples/MalevolentMucs/`.
New complete presets use `.marbls` and new collections go to `Samples/MARBLS/`.
The checkout stays at `MalevolentMucs-VST` until validation finishes.

## Performance before the rename — 2026-12-17

The local build `e76c6eea` passed both 30-minute Ableton Live tests
at 48 kHz and 128 frames, with one and four instances. Live is the release
benchmark for sustained performance. Standalone SDK stress tests
still recorded calls over the quarter-block budget. Those tests run without
an audio device. Other release checks
remain open. The installed build at that checkpoint was `759e3ba7`.

## Earlier qualification results — 2026-12-15

On Apple Silicon in Live 12.2.7 on macOS 26.6.2, Oberon passed all
36 listening checks
on build `500143ee` with headphones at 48 kHz. The drum, vocal and field
exercises included assisted edits. In compact windows, scroll to see the
selected lane and check pitch values in an expanded view if clipped.

The December 11 build
removes the hidden qualification commands. **Media** now offers only replacement,
relinking, project collection, project folder selection and portable preset save/load.
Normal Live Set saves still reference the selected file in place.

This remains a development preview. T090 native lifecycle was accepted by the user
without new measurements or a newly identified tested candidate; see the
acceptance receipt.
The 30-minute four-instance repeat
on `500143ee` met the callback budget at 48 kHz and 128 frames. The
first run
exceeded it while other applications were competing for CPU time.
Allow extra CPU headroom for dense arrangements. The single-instance run
also met the budget for 30 minutes at those settings. The other 17 rate and buffer
combinations have SDK functional coverage only.
The optimized build
met the quarter-block budget in a short Live test replacing five-minute
192 kHz samples during playback. The previous build missed 449 deadlines.
A longer test with memory tracking
missed deadlines with the editor open and closed. The updated reader
met the budget in both editor states on the extended workload. Its
five-minute stress samples contain silence. Dense non-silent 192 kHz
timing remains open. In the Live memory test,
one instance on `0c80cff3` stayed within the steady and replacement limits.
The December 15 sustained runs apply only to `500143ee`.
T037 passed on the cleaned arm64 candidate `dc96af66` in
Live 12.2.7 on macOS 26.6.2. The plugin accepted 458 fixtures and produced the
expected rejection for the other 51. All 458 accepted fixtures passed instrument
playback comparisons, and both Finder drop checks passed. Live itself accepted
363 fixtures and rejected 146. T091 render and freeze qualification
passed for linear timelines, with loops and seeks verified in real time only.
Those earlier tests have not been repeated in full on the listening build. [Native import evidence](tests/qualification/native-import.md)
· [Local audit instructions](docs/DEVELOPMENT.md#local-qualification-storage)

## Import and route the preview

After an explicitly approved test installation and Live rescan, add
**MARBLS** to an empty MIDI track in an isolated Set. It is an instrument:
its stereo audio goes directly to the track output; no downstream synthesizer or
MIDI-output routing is needed.

1. Open the editor and choose **Import**, or drop exactly one file from Finder.
2. Wait for **Ready**. Check the filename, duration, channel interpretation and
   waveform. The full recording starts with up to 16 equal slices.
3. Start Live's transport. Default lane 2 plays generated slices; output starts
   at -12 dB. Stop transport to release playback. **Panic** releases voices and
   resumes on the next transport start or accepted MIDI trigger in MIDI mode.
4. Use **Cancel** while loading to retain the previous recording. Closing the
   editor leaves an accepted import running; reopen it to see the result.

Imports read external files without editing them. The limits are 2 GiB logical
source length, 300 seconds, and 512 MiB decoded playable storage. The supported
encoding/attribute matrix and explicit rejections are in the
[import contract](specs/001-generative-sample-manipulation/contracts/import-media.md).
Plugin support for aliases and AAC is tested separately from Live's own import
acceptance. Live Browser drag/drop and clip warp metadata are not promised.

Try a drum loop with 16 slices and lane 2 enabled. Stop Live, select a hit
and audition it before moving its left boundary closer to the attack. For a
vocal or field recording, try four longer slices and reverse one lane. Use
**Capture Pattern** before changing the direction so you can return to the first take.

## Explore the recording

Drag the green waveform handles to change the region; drag interior slice lines
to move boundaries without crossing them. Drags commit on release. **Slices**
sets the requested count (1–64); very short regions may have fewer effective slices.
Changes affect future events. Click a slice, then use **Audition** while stopped;
it plays forward with lane 2's base pitch, length, level and pan without advancing
the pattern. Double-clicking a slice also auditions it.

The **Explore** screen puts Rate, Rhythm Bias, Jitter, Spread, Steps and Deja Vu
on large dials. Select a colored lane to reveal its position, transpose, length,
direction and individual **X amount** controls, with level and pan alongside.
X1 controls lane 1, X2 lane 2, and X3 lane 3; selecting a lane does not enable it.
Lane 2 is selected initially. **Details** holds deeper clock/distribution settings,
trigger source, restart mode, fades and bypass. Output and Panic stay in the header.

Drag dials vertically, hold Shift for fine adjustment, or edit their displayed
numbers. Double-click a dial to restore its default. Hover or focus a control for
a short explanation. Both memory groups start Off: set Rhythm Memory or X Memory
to On to hear Deja Vu, or Locked to hold that group's center behavior. Percentages
show control amounts, not linear event probabilities. **Animate artwork** toggles
the gentle lane-activity illumination of the sacred geometry. Smaller windows
scroll; the artwork setting and selected lane apply only to the open editor.
The frozen T089 editor passed the native compact-window scrolling and close/reopen
checks in Live 12.2.7; see the listening record.

In Live 12.2.7, opening and closing the VST3 editor can lead to a save
prompt even when Undo is empty. An independent plug-in with no controls
reproduced this behavior with unchanged state. Save the Set if you made
any changes you want to keep.

Pitch changes speed and duration together: +12 semitones doubles speed, -12 halves
it. Mono uses equal-power pan; stereo uses balance and keeps channel order. Level,
pan and output changes ramp over five milliseconds. Output starts at -12 dB and
uses an explicit -1 dB sample-peak saturator; dense overlap can sound saturated.
The lane summaries show voice counts; the footer shows dropped events. At the
polyphony limit, new triggers are skipped rather than cutting off an existing voice.
Host loop wraps release sounding voices: disable Arrangement Loop when comparing
full slice durations. A four-second slice takes about eight seconds at -12.

The [variation walkthrough](tests/qualification/us2-variation-listening.md) passes
on the frozen T089 candidate with drum, vocal and water-drop recordings. All three
variation trials finished within five minutes and sounded clean to the named
listener. Focused stereo, pitch/direction, overlap and usability checks also pass.
This scoped acceptance does not complete native import parity, offline
rendering, sustained performance or final release qualification.

## Save, move and recover a recording

Import and ordinary Live Set saves reference the recording in place. They preserve
your source file and save the patch, working pattern and capture, but do not embed
audio or make a backup. Keep the referenced file available when reopening the Set.

For a project you intend to move:

1. Choose **Media → Collect Sample Into Project** and select the Live Project folder.
   The plugin writes verified media under `Samples/MARBLS/`, preserving the
   original recording. It copies matching uncompressed WAV or AIFF media and
   writes a lossless WAV from the loaded samples for compressed, changed or
   unavailable sources.
2. Wait for the collection success message, then **save the Live Set** to retain the
   new reference. Collection affects this instance; repeat it for other instances.
3. Move the complete Project folder and reopen the saved Set. In Live on macOS,
   MARBLS can recover missing collected media from the folder containing the Set
   once Live supplies its document URL. Wait for recovery before starting playback
   or export. This works when the Set sits beside the project's `Samples` folder.
4. If the Set still shows Missing Sample, choose **Media → Select Project Folder**,
   select the new root, wait for recovery and save the Set again. MARBLS verifies
   the saved media identity before using the file. A changed file stays silent.

Live 12.2.7 on Mac left a WAV referenced only by MARBLS outside the project
during **Collect All and Save**. Use the plugin's collection action above.

**Media → Save portable preset…** writes one `.marbls` file containing the full patch
and playable audio. Saving it leaves the active instance's reference unchanged.
**Load portable preset…** loads that file directly without creating a permanent
sample library. After loading, ordinary Set saves reference the `.marbls` file:
keep it available, or collect its audio into the project and save the Set. Choose
an explicit destination; replacing an existing preset requires confirmation.
Saving over the original recording or currently referenced media is refused.

Missing or changed media on reopen keeps the saved controls, region, slices and
capture but produces silence. **Relink matching sample…** accepts matching playable
audio and preserves those edits; **Replace recording…** deliberately selects different audio
and resets the region, slices and capture only after the replacement succeeds.
Failed or cancelled interactive loads preserve the preceding usable patch.
Damaged or unsupported saved state is rejected without partially applying it.
All these operations work locally without uploading recordings or requiring a
network connection.

Wait for **Ready** after an interactive Import, Relink or portable load before
playing or exporting. Reopening valid playable state in a Live Set prepares its
media before restoration succeeds; it needs no extra manual wait before export
or freeze. Missing/Changed Sample requires recovery, rather than a longer wait.

Recovery acceptance is scoped to its recorded evidence. T076 collection trials
passed ten project moves with native state/audio checks and reported listening on
the identified development candidate. T075 portable recovery
was accepted on Oberon's report that all trials and recovery/failure cases passed;
the test environment was destroyed, and artifacts and exact tested build/settings
are unavailable. That report is not an independently verified comparison.
Final-candidate recovery revalidation and release qualification remain open.

## Development and evidence

Current source builds provide **Capture Pattern**, **Reset to Capture** and **New
Pattern**. Capture retains the controls, geometry and complete generator state;
while playing, the indicator stays **Pending** until a complete native boundary
is acknowledged. Reset restores that retained patch and updates the host's cached
parameter values. New Pattern evolves working state and preserves the capture.
The original Rhythm/X Off, On and Locked modes remain independent. These actions
are outside the 64 automatable parameters. See [pattern behavior and limits](docs/PATTERNS.md).

The T061 Reflections listening walkthrough
passes on the frozen T089 candidate in Live 12.2.7 at 48 kHz/128 frames. Captured
controls and sound returned together after exploration and New Pattern. Repeatable
retained edited controls across restarts; Fresh continued variation. Independent
memory locks, both X clock choices, stopped Capture/editor reopen, Stop/Panic and
source replacement passed the recorded qualitative checks. Running Capture completed
to Available; intermediate Pending display was not independently observed.
See the qualification summary above for later linear render and freeze results.

See [development setup](docs/DEVELOPMENT.md), [editor ownership](docs/IMPORT_EDITOR.md)
and the [product specification](specs/001-generative-sample-manipulation/spec.md).
Historical task and validation ledgers live in the local qualification archive. Final-candidate lifecycle revalidation,
render/freeze revalidation and release acceptance remain open; performance
dispositions are listed above.

Build, test, installation commands and pinned toolchain requirements are in the
[developer guide](docs/DEVELOPMENT.md). Building alone does not install a plugin.
[Licenses and attribution](licenses/THIRD_PARTY_NOTICES.md) cover retained
Cobbles/Marbles, JUCE and Steinberg sources; the project is AGPL-3.0-only.

## Choose lane triggers

With Trigger Source set to Host, each lane has its own **Trigger Mode**: Rhythm
follows its generator gate, Beat uses a fixed host-grid interval, and Random chooses
a new gap from 1/8, 1/4, 1/2, 1, 2 or 4 quarter-note beats. Beat Interval selects
among those values for Beat mode. Every triggered voice reads that lane's current X.
For example, set lane 2 to Beat with interval 1 for one trigger per quarter-note
beat, then enable lane 1 in Rhythm mode to add generator-driven events.
**Polyphony** limits each lane to 1–8 overlapping voices. Lowering it lets existing
voices finish; new triggers are skipped while the lane is at capacity.

## Trigger lanes with MIDI

Current source builds support MIDI triggering while Live is playing or stopped.
Choose **MIDI** as Trigger Source in Details. Notes 36, 38 and 42 trigger enabled
lanes 1, 2 and 3 on any channel; velocity controls level. Note-offs leave one-shots
running. Simultaneous notes share one generator clock; duplicate notes for a lane
use the final velocity. Rhythm gates do not add extra sample triggers in MIDI mode.

Dense note streams can queue at the generator's native clock rate. The footer's
**Clock** count shows queued groups; hover for the maximum extra wait, which is
separate from plugin latency. **Drops** reports overload. Panic clears queued notes
and releases voices; a later accepted note resumes playback. These MIDI paths pass
automated SDK/reference tests. T097 also covered stopped MIDI and transport playback.
