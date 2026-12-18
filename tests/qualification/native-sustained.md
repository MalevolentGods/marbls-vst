# T092 — four-instance native sustained workload

Passed on repeat on 2026-12-15. The
earlier bypass is historical.
Use the automated Live procedure
for the December 15 candidate. The original manual report checks below remain
useful for comparing historical exports. T093 and T094 remain separate.

`python3 scripts/verify-timing-report.py REPORT.json` checks a flattened
`PluginSession::TimingReport`: copy `stats` fields to the root, `timebase` fields
as `numerator`/`denominator`, and retain `observed`, `missedDeadlines`,
`samplesComplete` and `deadlinePassed`. Integers must remain exact JSON integers.
The tool checks nonempty matching counts, no losses/errors/deadline misses, and
histogram/maximum consistency. Its result is only report consistency, not native
acceptance: it cannot prove provenance, quiescence, duration, workload, overhead
or independently recompute per-callback deadlines from an aggregate report.
The December 11 build removed the Option-Media clipboard export. The
historical manual pilot
obtained stable snapshots on a diagnostic build with the audio engine off.
Future measurements require a qualified extraction method, independent proof of
quiescence and candidate identity. UI counters alone cannot supply the reports.

Check the two exports from the same instance with:

```sh
python3 scripts/verify-timing-report.py first.json --stable-with second.json
```

Both reports must pass individually and every timing field must match. A changing
count, maximum, histogram or timebase fails. Matching reports alone cannot prove
instance identity, elapsed time or host quiescence; retain those observations
separately. This external harness does not change the plugin or waive overhead
qualification.

Use four final-candidate instances in an isolated Live Set at 48 kHz, 128 frames,
120 BPM for 30 uninterrupted minutes. Each uses a 30-second stereo owned source,
three enabled lanes and enough event duration/trigger density to attain 24 simultaneous
voices. Vary pitch/direction and automate parameters throughout; concurrently replace
one source. Record actual device, driver, clock, host/OS versions and the workload/Set.
Run without unrelated builds, sanitizer work or correctness stress processes.

Before measurement, qualify timer overhead and the complete `process`/`setProcessing`
entry scopes for this candidate. Capture the product TimingReport counters, histogram,
maximum, timebase and deadline failures with a verified off-audio extraction method.
After the run establish host processing quiescence and wait for the monitor's final
drain. Require begun == completed == observed, zero lost/invalid samples, reconciled
histogram/maximum and a nonempty measured callback set. A live UI snapshot cannot
replace this final record. If extraction/overhead is unavailable, mark BLOCKED.

Every nonzero callback must satisfy the exact, strict inequality:

```
4 * ticks * timebaseNumerator * rate < frames * timebaseDenominator * 1000000000
```

A callback at or above the threshold is FAIL; missing records invalidate acceptance.
Do not use a percentile, average or rounded microseconds to waive a maximum failure.
Account for end-record publication overhead outside the internally measured body.
Record host load and an independent dropout/continuity observation, not just the plugin
counter. Check finite output, no attributed dropouts/crashes/hangs and bounded shutdown.

Save candidate/source hashes, settings, workload, duration, counts/distributions/maxima,
overhead, independent continuity evidence and outcome in `evidence/realtime/four-instance/`.
This procedure does not complete the separate rate/buffer matrix or human listening.

The external `timing_overhead` Release harness reports paired outer-call minus
inner-entry durations as `outside_internal_timer`, including publication and
harness/guard cost. See paired measurements.
These short empty-fixture measurements do not establish a native overhead bound.

A prepared and natively reopened workload
is available in ignored build storage. Its four states and twelve pitch envelopes
pass exact inspection. Generated envelopes must include the initial pre-zero
value; omitting it changed the restored pitch controls in the retained native
negative controls. This baseline does not establish runtime voice attainment,
route, overhead, continuity or sustained performance acceptance.
