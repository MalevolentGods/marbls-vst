# MARBLS for Apple Silicon · playtest 9054260f

Try this VST3 in a new Ableton Live Set or a copy of a project. This build
reports version 0.1.0. Use **9054260f** when sending feedback.

Requires macOS 26 or later on Apple Silicon. Tested in Live Suite 12.4.17
on macOS 26.6.2 at 48 kHz with a 128-sample buffer. The plug-in is ad hoc
signed and has no Apple notarization. If macOS blocks it, leave security
settings in place and report the message.

## Install and make a sound

1. Quit Live. Back up any existing MARBLS or MalevolentMucs VST3 outside
   all plug-in folders. They share an identity, so keep just one installed.
   Check both the system and user Library folders.
2. In Finder press Shift-Command-G and enter `~/Library/Audio/Plug-Ins/VST3/`.
   Copy **MARBLS.vst3** there. Reopen Live with VST3 system folders enabled.
   Rescan if needed and look under Plug-Ins → Malevolent Gods.
3. Put MARBLS on a MIDI track. Import a short drum loop and wait for Ready.
   Start Live's transport in Host mode. Try Position Amount on lane 2,
   then add a little Reverse Amount.
4. Choose Capture Pattern and let it finish. Try New Pattern, then Reset
   to Capture. Repeatable restarts the pattern with the current controls.
   Fresh lets it evolve across transport changes.

## Save and reopen

Keep your original recordings. Saving a Set normally references the audio.
For a movable project, use Collect Sample Into Project on each instance,
choose the project folder and save the Set at its top level. Reopen the Set
and let recovery finish before exporting. If needed, use Select Project
Folder or Relink with the original file. Save Portable Preset stores a patch
and its audio together. Keep the resulting .marbls file.

A sample swap during playback produced a brief gap (16 ms) in a four-instance
test. Stop playback before switching sources if a gap would spoil a take.
Use this build for studio trials until listening and wider testing are complete.

## Feedback and rollback

Please include the build code, Mac model, macOS and Live versions, sample
rate, buffer size, what you tried and what you heard. Reports of missing
audio on reopen, clicks, gaps or unexpected pattern changes are especially
useful. No project or recordings needed.

To roll back, quit Live, remove this copy, restore your previous plug-in
and open your original Set.

## Source and verification

Run `shasum -a 256 -c SHA256SUMS` from the unpacked folder in Terminal.
See LICENSE and licenses/THIRD_PARTY_NOTICES.md. Extract source.tar.gz
for the corresponding source, use the toolchain in docs/DEVELOPMENT.md
and run `make plugin PRESET=release`. Local test evidence, personal media
and the private excerpt recipe are excluded. Test metadata and documentation
are edited for privacy.
