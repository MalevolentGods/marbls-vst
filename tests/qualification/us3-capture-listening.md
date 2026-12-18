# T061 — capture, exploration and restart listening

Status: PASS for the frozen T089 candidate/configuration recorded in
evidence/listening/us3/progress.json. Listener: **oberon**. Use an isolated Live Set and a tested build
that includes Capture Pattern, Reset to Capture and New Pattern. The installed frozen
T089 candidate is identified in `evidence/native/candidate/manifest.json` and
`evidence/native/installation.json`. Generated-tone Capture/Reset, captured-Set reopen
and Repeatable control-retention smoke checks pass under
`evidence/native/us5-lifecycle/capture-smoke/`; the completed musical-material procedure is recorded separately in
evidence/listening/us3/README.md. Earlier US3 setup remains historical evidence. Record the actual bundle
hash, Live/OS versions, audio device, sample rate and buffer size for this session.

Import `tests/fixtures/generated/owned-reflections-30s.wav`. Its authorized original
is under `~/Projects/Music/Final Cuts/Singles/Reflections/`; do not move, rename or
edit that original. Keep observations and control settings under
`evidence/listening/us3/`. The current candidate includes host state restoration;
complete native save/reopen and media-recovery qualification remains assigned to T075.

1. Start playback from a recorded transport position with Repeatable selected.
   Choose audible region/slice/lane settings. Capture while running, then confirm
   Available and enabled Reset. Pending lasts until the next complete native
   boundary; it can finish between display refreshes. Record whether Pending was
   visible, without treating an unobserved intermediate display as observed.
2. Record the captured controls and musical result. Change region/slices, pitch,
   length, direction and at least one lane level. Explore, then use New Pattern.
   Confirm working variation changes and the retained capture remains Available.
3. Reset to Capture. Confirm the region, slices and every changed visible control
   return. Restart from the same transport position and listen for the captured
   musical result. Inspect Live's corresponding device parameters to confirm its
   values agree with the editor. Listen for unexpected clicks or stuck voices.
4. Change controls again, then stop/start in Repeatable. Confirm current controls
   remain while the captured generator baseline returns. Compare Fresh: evolution
   should continue instead of repeatedly returning to the capture. Restore the
   original transport position/settings for each meaningful listening comparison.
5. Exercise Rhythm and X memories independently: Off/On, On/Off, Locked/On and
   On/Locked, then both Locked. Vary Deja Vu around its center and extremes. Use
   at least two differing X clock choices. Describe what changes, including Y
   evolution where observable; do not infer audible Y behavior from a moving UI.
6. Stop, capture another complete baseline and confirm immediate Available. Close
   and reopen the editor, then explore/New Pattern/Reset again. Replace the source
   using a second owned test copy and confirm the old capture is unavailable.
7. Check Stop and Panic during overlap and after Reset. Record any stuck sound,
   unexpected jump, inconsistent controls, pending action that never completes or
   host/editor disagreement with steps sufficient to reproduce it.

Record observed outcomes, settings and failures rather than a blanket approval.
This procedure does not qualify Set reopening, pending-action project recall,
offline/freeze matching or sustained deadline behavior. Those remain assigned to
T075/T088/T091 and the performance gates. Do not check T061 complete until its
named native/listening observations are recorded.
