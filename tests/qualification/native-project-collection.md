# T076 — native project collection and relocation

Trials 03–10 can use the [external collection harness](native-collection-batch.md)
for isolated preparation, owned moves, state/audio verification and resumable
native checkpoints. Native actions, listening and the failure scenarios below
remain required. Trials 01–02 retain their existing evidence and checkpoints.

Status: PENDING. Listener: **oberon**. Use the tested T089 recovery candidate in
`evidence/native/candidate/manifest.json`, isolated Live Projects, and the named
native target. Verify the installed executable and source hashes against that
manifest, then record those hashes, Live/OS, device/driver, rate/buffer, timestamps
and project/source inventories under `evidence/native/us4-collection/`. The older
US3 preview is not the recovery candidate. Bundle validation and automated
collection results do not complete the native relocation trials below.

The fallback collects this instance's sample. Every changed instance reference must
then be saved in the Live Set. It does not establish support for Live's separate
**Collect All and Save** command.

1. Create ten independent qualification-owned Live Projects. Alternate int32/float32
   fixtures; include verified source-copy and typed-WAV fallback cases by removing
   only a qualification source copy after it is loaded. Never move or modify the
   user's originals. Record distinct working controls and a retained capture, source
   and canonical playable hashes, geometry/slices and baseline audio per trial.
2. Select **Media → Collect Sample Into Project...**, choosing that trial's project
   root. Confirm the project-relative reference and **Save the Live Set** status.
   Inspect `Samples/MARBLS/`: the collected file must have matching playable
   identity; exact-source copies must also match the source file hash. Save the Set,
   close it and reopen. Verify working controls, capture/Reset and baseline sound.
3. Make the original qualification copy unavailable and close the Set. Move the whole
   owned project to a new qualification root, leaving the old project root absent.
   Reopen the moved `.als`. If Missing Sample appears, choose **Media → Select Project
   Folder...** and select the moved project. The plug-in must verify the referenced
   file and playable identity before activating audio. Record whether relink was
   needed rather than assuming host path updates.
4. Save the Set with the updated root, close/reopen again and verify persistent
   project-relative recall without the original or old root. Compare exact musical
   state and aligned baseline/recovered audio (error ≤1e-5); record listener observations
   and any initial silence. No global library or original absolute path may supply
   the audio. Keep one row per trial with Set/collected-file hashes and comparison
   evidence. Automated SDK trials do not substitute for these native rows.
5. Use additional owned projects for exact-file reuse and conflicting destination
   names. Pre-existing unrelated file hashes must stay unchanged; a differing file
   must not be overwritten. Test cancel, unwritable/constrained-volume destinations,
   and interrupted publication in isolated disposable fixtures. Verify the prior
   reference/patch and source remain intact; document any harmless retained orphan
   or cleanup warning. Never fill the main volume or modify a production project.
6. Try a wrong project folder and changed collected file, then the correct matching
   folder/file. Wrong identity must reject without changing retained musical state;
   a successful relink must restore it. Confirm ordinary later Set saves do not
   create additional media copies. Check source and unrelated-file hashes again.

Keep Native Collect All and Save in a separate **NOT QUALIFIED / optional** row unless
it is explicitly tested. It is not a prerequisite for the fallback. Mark T076 complete
only with all ten native relocation trials and isolated recovery/failure results.
