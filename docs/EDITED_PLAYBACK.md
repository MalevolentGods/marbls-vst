# Edited playback and audition

Mapped events copy their source generation, source-frame extent, direction,
transpose and envelope at start. Geometry edits reach the processor through the
revisioned coordinator and affect future events. SincReader retains the same
`ceil(extent / step)` count in either direction, including fractional repitch and
one-source-frame events. Existing voices never read a changed slice map.

Each voice starts at its mapped lane level and pan. Subsequent level changes ramp
linear amplitude; pan changes ramp the pan coordinate. Both take exactly
`ceil(hostRate * 0.005)` samples from the current value. Mono uses equal-power pan;
stereo preserves channel order and uses cosine balance with unity center. The
output stage has the same amplitude ramp before its existing -1 dB sample-peak
saturator. Repeated targets do not restart ramps. Unprepared OutputStage instances
retain instantaneous static gain for standalone transfer-function tests; the real
processor always prepares the ramp at the host rate before rendering.

Muting a lane releases its existing voices and prevents subsequent mapped events.
Forced releases use the current configured fade-out capped at 50 ms, at least one
sample, and cannot extend a voice's remaining event span. A shorter subsequent
release starts from the current release gain. Releases still occupy the original
eight-per-lane / 24-per-instance slots. At capacity the new event is dropped and
an overload is counted; no generator state is touched.

Audition uses an ordinary lane-2 slot, the selected slice, forward direction,
base transpose/length/level/pan, velocity 1 and global fades/output. It ignores
lane enable and all modulation amounts. Admission checks published transport/MIDI
status; the audio boundary rechecks transport, MIDI voices, Panic and bypass.
It never clocks or draws from the generator. MIDI-origin voice accounting is
present here; actual MIDI ingestion remains the later host-integration task.

Accepted audition commands use the existing 32-entry journal and save reservation.
Pending wire kind 5 stores an integer slice index 0–63 in `value`, with `folded=false`;
existing kind numbers and the 26-byte entry size are unchanged. Zero-frame/no-buffer
calls may apply controls and geometry but retain audition intent. At the first
rendered frame, after same-offset parameter changes, audition maps the then-current
geometry and controls and either starts or is discarded by eligibility/capacity.
The consumed entry is not acknowledged before this boundary, so immediate saves
retain the request. Playing voices themselves are transient and are not serialized.

Evidence lives in T039/T041/T045. These are automated component and SDK-boundary
checks; Live, human listening, full host lifecycle/state restoration and sustained
callback timing remain separate qualification gates.
