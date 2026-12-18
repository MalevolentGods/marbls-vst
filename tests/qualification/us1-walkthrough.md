# T038 — first import-to-sound walkthrough

Status: completed with user-reported timing and listening observations; see
`evidence/listening/us1/`. Formal unfamiliar-musician recruitment was not recorded.
Listener: **oberon**, as selected in the implementation chat.
Source: the authorized isolated `owned-reflections-30s.wav` fixture; originals
under `~/Projects/Music/Final Cuts` remain read-only and unchanged.

Use a new isolated Live Set with one empty MIDI track. Record the candidate hash,
Live/OS version, actual output device/driver, sample rate and buffer size. Confirm
the plugin scanned and opened, then let the listener follow the README import and
routing instructions without coaching on hidden controls.

Start the stopwatch when the listener begins the import workflow. Stop when they
report hearing sliced lane-2 audio. SC-001 requires <=60 seconds; capture the
observed time and any confusion separately from decoder timing. Record whether
the waveform/metadata match, direct stereo routing works, the editor reopens with
the same sample, and Stop/Panic stop the sound. Note clicks, level jumps or other
artifacts in the listener's own words. Recheck original/copy hashes afterward.

Write observations under `evidence/listening/us1/`, retaining missing results as
PENDING. The current preview does not restore saved plugin state; do not use an
existing production Set. This walkthrough does not qualify later editing,
capture/portability, drum/vocal/field comparisons or sustained callback deadlines.
