# Pattern state implementation

The installed T089 candidate includes Capture Pattern, Reset to Capture and New
Pattern. Its exact identity and partial native qualification are recorded in the
native progress record.

Capture while the host is running becomes an ordered pending command. The audio
owner stops draining later commands, completes the next native five-frame group,
and retains the entire t/X/Y engine archive with current controls, source identity,
region, slices, factory-scale identity and private seed metadata. It then resumes
later commands. Capturing changes the Repeatable restart baseline without changing
working generator progression or clearing already scheduled bridge frames.

A stopped Capture uses the latest coherent coordinator mirror immediately. Its
complete captured value is already included in an immediate save. A bounded
immutable target updates the audio owner's capture/restart baseline on its next
callback without recapturing later controls or advancing the engine.

Reset stages the captured engine outside processing and restores captured controls,
geometry, engine and seed metadata together. Audio copies validated runtime fields,
releases old voices and clears bridge timing. A transport-only Repeatable restart
restores the retained engine baseline while preserving current controls; Fresh
retains working evolution. The engine's inherited memory algorithms are unchanged.

The coordinator has two ordinary immutable target slots, two reserved Reset slots
and one restored Capture-prefix slot. Each contains the patch value and prevalidated
runtime engine fields; slot ownership protects both until audio releases them.
Runtime processing never parses an archive, runs a system RNG, or accesses a
coordinator lock. Snapshots and telemetry remain bounded copies.

Saved pending Capture retains its completed engine/bridge prefix and earlier
controls/geometry. Later scalar actions replay in order, with at most two bounded
geometry/capture/seed targets. This context remains reserved until the final pending
Capture is acknowledged; retiring an earlier Capture cannot free its byte budget.
New Pattern preserves a capture that completes after its seed was staged, including
the original initial-restart archive. Full source replacement explicitly cancels
old-source Capture intent in the saved journal.

Reset uses an independent atomic publication, even when all 32 ordinary entries or
both ordinary target slots are occupied. It records which earlier revisions were
superseded, releases voices, drops pending auditions/Capture and applies the latest
validated Reset. Repeated requests replace an unconsumed publication without
overwriting a reader. A publication/acquisition race silences the affected callback
and retries the reserved request on the next callback. Immediate save retains the
Reset and any later accepted edits without labelling cancelled work as processed.

The editor exposes Capture Pattern, Reset to Capture and New Pattern without
adding host automation parameters. It shows Pending until boundary acknowledgement,
Available for the retained baseline and whether working state has evolved. Reset
is disabled without a capture. It updates all controller values and sends the
SDK's bulk parameter-cache invalidation from the UI thread. A rejected host
notification is retried on a later poll without repeating Reset; disconnect cancels
that retry. At the minimum editor width the buttons use shorter labels and retain
their full descriptions in tooltips.

Qualification is incomplete. The sixty controlled replay timelines under T060 and
sixty actual-SDK timelines under T088 pass. Host setState now waits for the worker's
restoration result before reporting success. One external-reference captured Set
has reopened in Live, with user-confirmed Capture availability, Reset and playback;
Reverse also survived Repeatable restart until an explicit Reset restored Forward.
These smoke checks do not complete the native recovery matrix, musical-material
listening, export/freeze comparisons or sustained deadline qualification.

New Pattern advances an unsigned private 64-bit sequence using multiplier
6364136223846793005 and increment 1442695040888963407. The action seed is the XOR
of its upper/lower 32 bits; zero becomes 1, and an immediate duplicate increments
with UINT32_MAX wrapping to 1. The ordinal increments once per accepted action.
Invalid zero previous seed or exhausted ordinal rejects. The sequence, ordinal
and exact action seed are persisted before audio handoff. Admission failure leaves
all values unchanged. Captured baselines survive New Pattern; without a capture,
the new engine also becomes the initial Repeatable baseline. All reseeding and
archive validation occur off audio.
