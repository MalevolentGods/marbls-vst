# T094 — integrated import, resource and response measurements

**T094 passed on 2026-12-15 for the measured workloads.** The Live allocation history
and reproduction procedure
bound the indirect storage left open by the earlier trials below. Use the
allocation markers before loading the nested instrument, with the editor
open and a fresh process. Read allocation history only after playback has
stopped. Allow for an extended profiler pause and keep the route monitor
running until the Set closes. A process-wide RSS delta alone is insufficient.
Earlier visible response and termination trials retain their original build
identities. T100 remains open.

## Earlier measurements

The extended comparison
reproduced the high-rate timing failure on the unmetered control and
observed zero misses in four updated Live trials. Reproduction and checks
include SDK heap history. Indirect memory attribution in Live remains open.
Close the test Set with New Live Set, discard only its disposable edits,
and let the observer finish before quitting Live. A device stop during
the observer's final polling interval invalidates that trial.

Use the
external host procedure
with an isolated Set. The host waits for playback at 24 voices and drives
portable saves, replacements, cancellation, source growth and recovery.
No action needs to be timed by hand. Preserve the active Set and settings.
Use fresh paths for retries and retain failed runs.

The Live report
records three replacements during active saves and 449 quarter-block budget
misses with 192 kHz sources. The optimized Live retest
recorded zero misses on the same workload. For cached test hosts, use the
distinct class and binary verification procedure.
The retirement and shutdown procedure
and visible feedback trials
cover three retirement waits, termination while hashing and status feedback
in Live. The first editor trial recorded one late callback before import.
The repeat recorded zero. The allocation procedure
adds image-local metering in a separate test build. Its Live trials
cover direct allocations with the editor open and closed. Both trials
missed the callback budget on the extended schedule. Indirect allocation
peaks remain open. The extended comparison above follows this schedule
with fixed minimum host positions and a common analysis interval.
Keep the retired manual workflow
and removed in-plugin diagnostics out of new runs.

## Acceptance criteria

Use an isolated Set and task-owned fixtures. Record host/OS/device/build identities,
process memory baseline and account-attributed plugin allocation, alongside process
baseline/deltas. Never alter source recordings. Recheck free space before generating
large fixtures. Use the pinned fixture recipes and exact supported import matrix.

Measure request acceptance through Ready end to end, including queue/retirement waits,
probe, complete-file hashing, decode, validation, waveform preparation and publication.
Include normal PCM (<=2 seconds), maximum supported imports (<=30 seconds), valid 2 GiB
large-padding/video-track cases and one-byte-over rejection. Retain bounded-read and
source-growth/cancellation evidence; do not time only decoder execution or exclude
queue waits. A timeout must retain the old patch and is a performance failure.

Measure UI acknowledgement for import/cancel/Panic and visible feedback (<=100 ms).
Exercise replacement while 24 voices play, repeated replacements, pending retirement,
and portable-save leases. Separate plugin-attributed allocations from unrelated host
memory; thresholds are <=768 MiB steady and <=1.5 GiB replacement. Record peak and steady
samples over time, active/retiring assets, voices/queues and the fixture identities.
Verify responsive shutdown after host-established processing quiescence and no audio
thread file access, allocation, blocking or reclamation.

Store commands, measurement method/overhead, time series, failures and retained-old-patch
proof in `evidence/realtime/resources/`. If attribution or native instrumentation is
missing, mark that metric BLOCKED; process RSS alone cannot prove account attribution.
Automated import-resource controls remain useful but do not substitute for this host run.

## Repeating the service timing checks

Use the [pinned toolchain](../../docs/DEVELOPMENT.md#pinned-build) and the
hash-verified local fixture corpus. Run the measurement by itself with
macOS decoder access. Supply a new directory for each acquisition.

```sh
python3 -B tests/support/ImportTimingTests.py -v
cmake --build --preset release --target import_qualification
python3 -B tests/qualification/run-import-timing.py build/import-timing-new
```

Check the final pass field and all 11 rows in `timing.json`. The three
normal requests use the 30-second, 48 kHz stereo PCM excerpt. The short
3,000-frame format fixture cannot establish the two-second criterion.
Four pairs cover the exact size and duration limits and adjacent failures.
The driver verifies hashes before and after each run, so the times describe
warm-cache imports. A partial report cannot qualify a run. Keep Live editor
feedback, concurrent replacements, allocation measurements and audio
deadlines separate. See the e76c6eea observations.

## Historical diagnostics and procedures through December 10

The Release preflight
reuses import_qualification plus import_resource_tests, import_service_tests and
codec_memory_tests. It covers nine hash-verified fixtures and retains the initial
sandbox AudioToolbox failure separately from the successful outside-sandbox run.
These service measurements and accounting controls do not establish native visible
response, allocation attribution or active-playback pressure.

The native harness audit and route retry
reconciles all 509 historical batch rows and verifies the existing harness. Their
elapsed telemetry lacks an independent request-to-observed-Ready endpoint; do not
promote `performance_passed` to the T094 deadline requirement. The stopped-only
batch cannot exercise active-voice replacement or overlapping portable-save leases.
The current native editor route remains blocked; a fresh isolated one-fixture
control is prepared. Live's unsaved state was separately saved and restored.

Subsequently, the user manually exposed the editor and Option-Media menu. The
native route control
passes one imported/decoded fixture on the current installed candidate. Editor
access is resolved for that session; manual Option-Media remains the working
diagnostic-menu route. T094 measurement and concurrent-workload gaps remain open.

A rebuilt temporary runner
now measures request API acknowledgement and request-to-observed-terminal time
independently of service elapsed telemetry. Controlled-clock regressions and
verifier negative controls pass, with focused Debug/ASan checks and Release SDK
validation. The candidate is staged, not installed or natively measured. This
addresses stopped-import measurement capability only; visible UI acknowledgement,
allocation attribution and active-playback workloads still need qualification.

The installed candidate native control
now verifies one small PCM import at 22.965542 ms through observed Ready, with
0.190292 ms API acknowledgement. Native Set and module identity are recorded.
Audio was off; visible UI response, maximum-file and concurrent-load measurements
remain separate. The next five-row size-boundary plan is prepared but unexecuted.

The size-boundary attempt
subsequently aborted on its first 2 GiB fixture: zero completed, five pending.
The runner discards detailed terminal diagnostics on this abort path; cancellation,
timeout and incomplete state cannot be distinguished from the retained journal.
Preserve this attempt and add tested abort diagnostics before a fresh retry.
No native boundary or deadline acceptance is established by this attempt.

The single 2 GiB retry
passes decoded verification and reaches polled Ready in 2.594144500 seconds.
Native UI completion and a separately saved/inspected Set are recorded. This
is stopped, audio-off import evidence for the short-audio 2 GiB container only;
the earlier abort remains unexplained and T094 remains open.

The size-before-retirement regression
reproduces and fixes oversized rejection blocked by two occupied sample slots.
The SDK harness verifies rejection with callbacks paused and valid replacement
completion after callbacks resume. Repeated valid imports with the audio engine
off remain limited by retirement; native revalidation of the fix is pending.

The native size-ordering retry
passes both the 30-second PCM import (81.501292 ms through observed Ready) and
subsequent oversized-video rejection (33.190083 ms). Saved native state confirms
retained PCM identity. This verifies the ordering fix while stopped/audio-off;
remaining response, memory, concurrent-load and duration qualification stays open.

The native duration batch
passes all four five-minute/one-frame-over cases at source rates 48/192 kHz.
Observed Ready takes 0.392409250 / 1.559969542 seconds; decoded samples match exactly.
Host callbacks run at 48 kHz/512 with transport stopped. These silent fixtures do
not establish listening, attributed memory or concurrent voice-load acceptance.

The current-candidate size batch
passes both valid 2 GiB imports (2.371689959 / 2.636132167 seconds through observed
Ready) and oversized audio rejection. Nine normal/size/duration cases now have
scoped evidence on the current candidate across three successful stopped batches.
Visible UI response, attributed memory, active-load and remaining safety/shutdown
measurements are still pending; historical failures remain preserved.

The Allocations feasibility probe
could not attach Instruments to the current Live process. Native allocation
attribution is BLOCKED through this tested route; the failed trace is preserved.
Two rebuilt SDK lifecycle suites pass but do not replace native evidence. Complete
allocation coverage, active-load driving and calibrated visible-response capture
remain instrumentation gaps. Do not change host signatures/security to bypass them.

## Temporary sampled resource capture

Harness validation
records a staged, not-yet-installed diagnostic candidate. After native candidate
identity verification, select the intended instance and Option-click Media… →
**Start resource capture (diagnostic)**. Perform a separately documented workload,
then Option-click Media… → **Stop and copy resource capture** and archive clipboard
JSON to a new evidence file. Stopping capture does not stop transport. Record the
instance, candidate hash, workload, host settings and start/stop observations.
Keep runs below roughly 80 seconds; the checker rejects any reported overflow.

Run `python3 scripts/verify-resource-capture.py /absolute/path/to/report.json`.
A consistency pass only verifies report structure and internal timing/counts.
The maximum observed reservation is not an allocation peak. Cached voice/transport
fields can be stale; separately sampled fields are not an atomic snapshot. This
capture supplies no lease history, calibrated visible response, listening result,
complete allocation attribution or proven 24-voice workload. Preserve gaps and
failed captures. The import batch still requires stopped playback and cannot
qualify active-playback pressure. Sampling overhead also remains unqualified.

The save-lease audit
revalidates three existing harness suites and documents the serialized media-worker
model. Native replacement admission during a held save lease requires direct
lease-lifetime/request events; latest-request telemetry or an overwrite dialog
cannot establish that overlap. Do not promote a manual sequential save/import
capture to save-lease concurrency acceptance.

## Conservative lease-event journal candidate

Validated instrumentation
adds media_events to resource exports in a new staged candidate. The installed
older candidate has no journal. After deployment and identity verification, the
same start/stop controls capture request admissions and portable-save lease
boundaries. Run the existing resource verifier: conservative_admission_overlaps
lists only Replace admissions inside complete captured save-lease intervals.
Zero entries means overlap was not established. Overflow, unmatched boundaries,
and leases held at capture edges invalidate overlap analysis. Sample and journal
clocks have separate start instants. External process/module identity is required.
No allocation-peak, audio-continuity or calibrated timing pass follows from an
overlap result. Instrumentation overhead and native execution remain unqualified.

## Automatic save-lease replacement diagnostic

Driver evidence records the
one-shot off-audio driver. Start playback and resource capture on the intended S01
instance, then Option-Media **Arm replacement during next save (diagnostic)...** and
select build/t094-replacement/B.wav. Use ordinary Media to save a portable preset to
a fresh build/t094-save-lease/overlap-01.mmucs path. The driver submits replacement
while the subsequent save holds a lease; the save may be cancelled before publication.
Wait for replacement Ready, stop/copy capture, then stop transport and archive JSON.
Do not reuse an existing destination or infer success from the UI alone. Verify with
scripts/verify-resource-capture.py: require a nonzero automatic replacement request
inside a complete lease interval, zero loss, and separately inspect sampled playback
and final state. Stop capture disarms. Admission overlap does not imply concurrent
writer/decoder operation or complete memory attribution. Remove diagnostic at T100.
