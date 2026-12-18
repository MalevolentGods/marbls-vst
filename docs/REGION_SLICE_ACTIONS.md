# Revisioned region and slice actions

`StateCoordinator::setRegion`, `setSliceCount` and `moveBoundary` accept edits off
audio. All coordinates are integer source frames. Regions are nonempty half-open
intervals inside the sample; requested counts are 1–64 and effective counts are
capped by the region length. Changing the region or requested count rebuilds equal
slices as `start + floor(i * length / count)`. Supported sample limits make the
checked multiplication fit uint64. One-frame regions retain a requested count
of 64 while exposing exactly one effective slice.

Only interior boundaries move. Their requested positions clamp between the
previous boundary plus one and the next boundary minus one. Endpoint edits,
invalid regions/counts and slice-revision overflow reject. Successful geometry
edits increment the slice revision; rejected/busy edits retain the entire prior
accepted patch, revision and journal.

Geometry targets share the existing two immutable target slots and the 32-entry
intent journal. The coordinator validates and reserves the resulting encoded
payload before publishing a target. A reader/target capacity limit returns Busy
without waiting. Immediate save folds accepted geometry into the mirror and
serializes the corresponding install intent, so the existing state wire schema
does not gain ad-hoc UI fields.

The internal mirror contains accepted values but omits the pending journal.
`targetFromMirror` makes a temporary coherent revision baseline for encoding a
new target. After admission, `installLocked` restores the actual completed
revision in the exported mirror, whose pending intents come from the journal.
External `install` inputs still undergo their original strict validation. This
also fixes a new sample being rejected merely because a scalar edit was pending.

The adapter must consume a geometry target by copying only its region/slices. Existing
mapped events and SincReaders retain their copied extents and source generation;
no sounding voice observes a mutable slice map. Geometry edits retain sample
identity/provenance, captured pattern, controls and generator archives. T045 adds adapter consumption and audition eligibility/output; editor gestures remain
T046. See [edited playback](EDITED_PLAYBACK.md) for the shared-pool and save behavior.

T039 contains the original red geometry/audition tests; T043 retains additional
save-capacity, queued-target and pending-scalar/replacement regressions. Its
geometry invocation remains separately selectable; T045 also runs the full audition assertions.
