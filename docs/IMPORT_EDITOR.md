# Import editor and Cocoa view

The initial editor offers Import, Cancel and Panic, plus a single-file Finder
drop target. The native asynchronous chooser uses the same accepted-file action
as drop. Cancel acknowledges through the instance service immediately; worker
cleanup can continue. Removing a view destroys its chooser and timer, without
cancelling an accepted import or retaining a PCM lease.

The editor displays the source filename, duration, mono/stereo interpretation,
sample rate, external-reference status and import errors. A full-region waveform
and its initial slice boundaries appear when preparation succeeds. Failed or
cancelled replacements retain the previous display. The source preview is a
fixed 2,048-point copy of the worker's extrema hierarchy, with its identity,
generation, original-channel provenance and warnings. There is no UI decode.

The runtime publishes at most 24 playheads, region/slices, transport/Panic state
and voice overload count through three fixed snapshot slots. Publication uses
bounded atomic operations; audio never invokes an editor or holds a shared
pointer to one. Serialized control readers copy the newest snapshot and release
its slot. The producer discards unread older reports, so closing an editor does
not fill a queue or stall processing. The display copies and slots fit within the
existing fixed service reservation; integrated process-memory measurement is
still required by T094.

The JUCE timer is configured with `startTimerHz(30)` (33 ms); import/cancel/Panic
acknowledgement is immediate in the action handler. This is a UI polling schedule,
not a real-time timer guarantee. Playheads from a retiring generation are omitted
when a newer recording is displayed. The waveform uses the stored source-frame
extent and represents both selected channels' extrema.

`IPlugView` attaches a JUCE component to the host's Cocoa NSView on the main
thread. It supports resize from 640x400 through 1600x1000 and removes its native
child on close. Tests create an owned hidden NSWindow and verify attach, resize,
remove and reopen, plus an actual run-loop timer and rendered component image.
These are Cocoa integration observations, not observations in Ableton Live.

Processor/controller communication uses `IConnectionPoint::notify`, without
casting the connection peer. Host-created messages carry two opaque 128-bit
values: an instance token and a fresh connection token. The reply must match the
current connection, so delayed replies cannot reopen a disconnected editor. A
module-local rendezvous table contains weak service references only; each
processor registers and revokes its own entry outside audio processing. It owns
no engine, RNG, media, worker or instance lifetime. No address enters a message
or saved state, and the processing path never accesses this table or its mutex.

Both connection orders work with direct links, the pinned SDK ConnectionProxy,
and synchronous/deferred attribute-copying proxies. The original interface-only
message failed the attribute-copying regression while investigating editor visibility in Live. The user subsequently confirmed
the editor is visible; the automation tool only captures Live's main window. The component does not advertise `kDistributable`;
separate-process controllers remain unsupported. Native retest evidence is kept
under `tests/qualification/evidence/native/us1-import/` and the red/green
regression evidence under `tests/qualification/evidence/automated/native-connection/`.

T027 retains ten intended failing behavior sections. T035 also retains the two
proxy connection failures before the message handshake fix. The checks cover
worker-only decode, <=100 ms action/cancel assertions, job survival, previous
preview preservation, large-waveform reduction, concurrent process/publication
and editor recreation, actual SDK views and Cocoa/button wiring. Native chooser
interaction, Finder delivery in Live, audible output and the named listening
walkthrough remain separate gates. Later tasks add waveform editing, all
performance controls, capture/recovery and the complete diagnostic display.
