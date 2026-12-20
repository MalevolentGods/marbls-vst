# MARBLS

**A generative sample instrument for Ableton Live 12.** Load one recording and play it through three independent lanes. Keep a drum hit on the beat, scatter reversed slices around it, or turn a single chord into a shifting texture. Capture a pattern you like and come back to it after experimenting.

[Download MARBLS](https://github.com/MalevolentGods/marbls-vst/releases/latest) · [Install](#install-marbls) · [Play a pattern](#play-your-first-pattern) · [Use MIDI](#play-with-midi) · [Share a project](#move-a-live-project)

![MARBLS Explore view with the Aurora chord waveform, rhythm and variation controls, and Lane 2 selected](docs/screenshots/explore.png)

## Install MARBLS

Download the ZIP for your computer from [Releases](https://github.com/MalevolentGods/marbls-vst/releases). Quit Live, unzip the download and copy the **entire `MARBLS.vst3`** into the folder below.

| Computer | ZIP name starts with | VST3 folder |
| --- | --- | --- |
| Apple Silicon Mac, macOS 26 or later | `MARBLS-macOS-arm64-` | `~/Library/Audio/Plug-Ins/VST3/` |
| Windows 11 x64 | `MARBLS-Windows-` | `C:\Program Files\Common Files\VST3\` |

On Mac, press **Shift–Command–G** in Finder and paste the folder path. The plug-in is ad hoc signed and has no Apple notarization. If macOS blocks it, leave your security settings in place and [report the message](https://github.com/MalevolentGods/marbls-vst/issues).

**Upgrading?** Back up the previous plug-in outside all scan folders first. MARBLS and its earlier name, MalevolentMucs, share the same plug-in identity. Keep only one installed.

Open Live and enable **Use VST3 Plug-In System Folders** in **Settings → Plug-Ins**. Rescan if needed. In Live’s browser, drag **Plug-Ins → Malevolent Gods → MARBLS** onto a MIDI track. MARBLS sends stereo audio straight to that track.

## Play your first pattern

You can start without a sample. The 12 factory presets come with four built-in recordings.

1. Open **Presets** at the top of the editor, choose **Aurora** and start Live’s transport. Listen for the chord playing at different speeds across the stereo field.
2. Select **Lane 2 / X2**. Change **Beat Interval** from `2` to `1` to hear a slice on every quarter note.
3. Click **Capture Pattern** and wait for **Available**. Try **New Pattern**, then change **Direction** to **Reverse**.
4. Click **Reset to Capture** to bring back the pattern, controls and slice edits you saved.

For a different starting point, try **Pendulum** for a plucked rhythm or **Meltdown** for a breakbeat cut into 64 slices. The preset menu shows the current sound’s name after you choose one.

## Slice your own recording

Choose **Import…** or drop one audio file onto the editor. Wait for **Ready**. MARBLS leaves your original file untouched.

- Drag the green handles to choose a region. Set **Slices** to divide it into up to 64 pieces, then drag the interior lines to fine-tune the cuts.
- Stop Live and double-click a slice to audition it. For drums, move the left edge close to the attack. For a vocal, try four longer slices.
- Choose a factory preset to hear its settings on your recording. **Capture first** if you want to keep hand-edited cuts. A preset divides the region evenly, and replacing the recording clears the previous capture.

Both platforms accept WAV, AIFF, FLAC, Ogg Vorbis and MP3. Mac also accepts compatible M4A and AAC files. The limits per recording are five minutes, 2 GiB on disk and 512 MiB decoded.

## Shape the three lanes

On **Explore**, select a lane to edit it. The **On/Off** menu beside its name controls whether it plays. Each lane has its own timing, slice position, pitch, length, direction, level and pan.

| To get this sound | Try this |
| --- | --- |
| A steady pulse with loose accents | Set lane 2 to **Beat** with interval `1`. Turn on lane 1, choose **Rhythm** and bring up **Jitter**. |
| Different slices on each hit | Raise the **X amount** beside **Position**. Each X dial sets how much the generator can vary the control next to it. |
| A low, slow layer | Set **Transpose** to `-12`. Playback runs at half speed. At `+12` it runs at double speed. |
| A repeating rhythm with changing slices | Set **Rhythm Memory** to **On**, leave **X Memory** off and move **Déjà Vu** toward the center. **Loop Length** counts how many decisions the generator remembers. |

Drag a dial vertically, hold **Shift** for finer changes or double-click to reset it. Hover over a control for a short explanation.

## Play with MIDI

Try **Meltdown** with a drum pad or keyboard. Open **Details** and change **Trigger Source** from **Host** to **MIDI**. Enable the lanes you want on **Explore**, then play these notes or draw them into a MIDI clip.

| MIDI note number | 36 | 38 | 42 |
| --- | --- | --- | --- |
| Lane | 1 | 2 | 3 |

Velocity controls level. Each slice plays as a one-shot, so releasing the key lets it finish. You can play with Live’s transport stopped. **Panic** releases sounding voices and clears queued notes.

![Meltdown in Details with 64 drum slices, MIDI selected as Trigger Source and Restart Mode set to Repeatable](docs/screenshots/details.png)

Back in **Host** mode, **Restart Mode** controls what happens when you start Live again. Choose **Repeatable** to replay the captured pattern with your current controls, or **Fresh** to let the pattern keep evolving. Use **Reset to Capture** when you want the saved controls back too.

## Save a User preset

Open the preset menu, choose **Save preset…** and enter a name. Find your saved sounds under **User**.

| Include sample | File | What you get |
| --- | --- | --- |
| Off | `.marbls-settings` | Musical settings and an equal slice count to try on another recording. |
| On | `.marbls` | The complete playable recording, exact cuts and pattern in one portable file. |

A portable preset includes the **whole recording**, even if you selected a short region. Check what you’re sharing. Once you load a portable preset, keep the file available for Sets that reference it.

Use **User → Show User folder…** to find your presets or add existing `.marbls` and legacy `.mmucs` files.

### Use Ableton’s User Library

Choose **Presets → Ableton User Library** and select the same library folder you use in Live. **Save to User Library…** puts sounds under `Presets/MARBLS/`. **Import sample…** opens `Samples/MARBLS/`.

Connect the library separately on each computer and copy or sync the files yourself. **Disconnect library** forgets the location and leaves your files in place.

## Move a Live project

**Saving a Set keeps a reference to your recording.** Live’s **Collect All and Save** can miss files used only by MARBLS. Before moving a project or sending it to a collaborator, use matching Live and MARBLS versions and follow these steps.

1. In each MARBLS instance, choose **Media → Collect Sample Into Project** and select the Live Project folder.
2. Wait for collection to finish, then **save the Set**. MARBLS stores the audio under `Samples/MARBLS/`. This also makes compressed sources such as M4A playable on Windows.
3. Copy the whole project folder. Reopen the Set and check playback before exporting. On Mac, automatic recovery works best when the Set sits beside the `Samples` folder.
4. If a sample is still missing, choose **Media → Select Project Folder**, select the copied project folder and save the Set again.

## Troubleshooting

- **Missing or changed sample** — Use **Relink matching sample…** to keep your edits. **Replace recording…** loads different audio and resets the region, cuts and capture.
- **Ready but silent** — Check that a lane is on. In **Host** mode start Live’s transport. In **MIDI** mode send the note for an enabled lane.
- **Some hits disappear** — Check **Drops** in the footer. Increase the lane’s **Polyphony** up to eight voices or shorten **Length** to reduce overlap.

[Report an issue](https://github.com/MalevolentGods/marbls-vst/issues) with your MARBLS version, operating system, Live version and steps to reproduce it. For audio glitches, include your sample rate and buffer size.

---

[Build from source](docs/DEVELOPMENT.md) · [Mac qualification](docs/MAC-RECOVERY-TIMING.md) · [Windows guide](docs/WINDOWS.md) · [AGPL-3.0-only](LICENSE) · [Third-party notices](licenses/THIRD_PARTY_NOTICES.md)
