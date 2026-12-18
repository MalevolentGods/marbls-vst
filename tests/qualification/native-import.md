# T037 — native import comparison

For the remaining instrument-output layer, use the
[external batch-render harness](native-render-batch.md). Its
native control, pilot, and ordinary results
pass for all 454 accepted ordinary fixtures on the recorded candidate, including
control/pilot native-save/reopen repeats. The
four boundary renders
also pass, bringing accepted instrument-output coverage to 458/458. The
latest derived matrix
resolves all 509 Live-format outcomes: 363 acceptances and 146 rejections.
The Live clip API batch
recorded 132 exact-file rejections with two WAV controls. The
cleaned-candidate checkpoint
resolves protected AAC: the clip API inserted a positive-duration clip, but the
native export was exactly silent in its region with two passing WAV controls.
Earlier Finder and Browser responses remain recorded for their individual routes.
The cleaned candidate has 458 verified instrument-playback rows using archived
PCM, including all four boundary cases. The
ordinary chooser matrix
has all 509 verified import outcomes, including 51 expected rejections and
458 successful imports with independent PCM comparisons. In-flight cancellation,
completion across editor closure and replacement during playback passed.
The Finder drop receipt
records a single-file import and retention of that recording after a multi-file
drop. A separately saved Live Set verifies the retained source and audio identity.
This tooling is entirely outside the plugin and preserves decoder, playback,
Live-format acceptance, listening, and real-time/freeze evidence as separate gates.

Status: PASS on the documented cleaned candidate and Live target.

The [temporary batch runner](native-import-batch.md) was removed on December 11.
Use the ordinary chooser or Finder drop on the rebuilt candidate. Save portable
presets for independent payload inspection using owned destinations. Record actual
host observations and the loaded binary separately. Preserve historical results.

The historical manual T089 candidate is in `evidence/native/candidate/manifest.json`,
with its run under evidence/native/us1-import/t089/.
The temporary batch candidate
has its own identities and 509 passing import/decoded-content rows across the
ordinary batch and boundary completion; do not transfer
passes between these binaries. The earlier `us1-import/candidate.json` and
`matrix.json` are historical. Use Live
12.2.7 (2025-11-03_828a8aa814), macOS 26.6.2 (25G83), native arm64, and an isolated
Set/owned fixture copies. Record the actual audio device, driver, sample rate,
block size and Live scan result before running. Installation into the user's
plugin folder requires explicit authorization under the task execution rules.

`evidence/native/us1-import/t089/matrix.json` enumerates every fixture/attribute row
for the historical T089 candidate. The temporary batch has a separate matrix.
For each row, import its task-owned file into the candidate and separately into
a Live audio track. Record observed success/rejection, exact displayed duration,
channel interpretation, warnings/error text and evidence location. The Live
comparison establishes format acceptance only; this procedure qualifies the
plugin, not Live's own decoder, resampler or audio-track export implementation.
For accepted files compare the candidate's decoded content and instrument output
with the independent references under the declared playback and DSP settings,
using the fixed priming/alignment policy; never search for a better offset. Include
channel-marked multichannel files, malformed/truncated inputs and boundary files.

Keep decoded-content comparisons separate from rendered-output comparisons.
The lossless source-quantization tolerance in `validation.md` applies before
host-output float conversion. Record the candidate's native decoded payload
against its independent source-rate oracle. Existing Live audio-track exports
are supplemental diagnostics only. Their resampling/representation discrepancies
are not plugin failures or additional acceptance gates, and do not require further
Live-only controls. Preserve the historical measurements with that scope. They
neither replace nor block the candidate's decoded-content and instrument-render
checks. Native real-time/offline/freeze comparisons still test the plugin's output
through Live under T091; those remain required.

The 2026-12-05 instrument-render check
passes one matching-rate stereo WAV row on the temporary batch candidate, including
a repeat export after native Set reopen. Its independent oracle and fixed timing
do not qualify the remaining fixture rows or replace T091's real-time/freeze matrix.
The same evidence records native chooser cancellation, editor closure during
decoding, replacement during playback, and user-assisted single/multiple Finder
drops. Their scoped UI/state checks pass; measured continuity and shutdown timing
remain separate pending gates.

Exercise both the native chooser and a single-file Finder drop. Dropping multiple
files must leave the prior sample intact. Close/reopen the editor while loading,
cancel during preparation, and replace an active sample. Verify the source hashes
before and after. Record actual host behavior even when it differs from the
plugin contract; resolve discrepancies before claiming parity. Mark aliases and
AAC convenience routes separately from the native Live compatibility claim.

Keep every unobserved row PENDING. Do not treat the automated matrix or a working
bundle scan as evidence that Live accepted all codec/rate/depth combinations.
