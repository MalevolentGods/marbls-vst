# Native interface refresh walkthrough

Status: **PENDING**. Automated Cocoa attachment and screenshots do not establish
these observations. Use an isolated Live Set and an explicitly selected candidate;
the frozen installed preview does not contain this interface. Building does not
install or replace it. Record the bundle hash, host/OS, display scaling and audio
route with any results.

1. Open the candidate in Live, resize through 640 x 400, 1000 x 760 and 1600 x 1000,
   close and reopen it. Verify Explore/lane 2/artwork animation are the view defaults.
2. Import an owned recording and start transport. Try Rate, Rhythm Bias, Jitter,
   Spread and Steps. Hover and keyboard-focus controls to inspect musical help.
3. Select each lane; verify selection alone does not change the sound. Enable a
   lane separately, then adjust Position, Transpose, Length, Direction and each
   X amount. Check fine Shift dragging, typed percentages, fractional semitones,
   double-click defaults and host automation recording/playback.
4. Leave both memory groups Off, then enable one and explore Deja Vu. Check the
   hint, independent Locked behavior and nonuniform Loop Length menu. Capture,
   explore New Pattern and Reset to Capture; verify host and editor values agree.
5. Tab through both screens at the smallest size. Focused parameters must scroll
   into view, retain visible focus and support keyboard edits without trapping
   focus. Change lanes while scrolled; the view should stay at the same position.
6. Watch the geometry during lane activity, then disable Animate artwork. It should
   become static immediately without affecting playback. Stop/Panic must remain
   accessible while scrolled, importing or showing a recovery confirmation.
7. Exercise missing-media recovery and a portable overwrite prompt. Verify the
   reason, Cancel, Replace file and Keep existing remain legible and clickable.
8. Record any clipping, pointer jumps, unintended edits, UI stalls or audible
   discontinuities. Listening and sustained callback timing require their own
   recorded evidence; a successful visual walkthrough does not complete them.
