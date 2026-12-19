# Mac project recovery and sustained timing

**The final macOS build passed both sustained deadline checks and automatic
project recovery on 2026-12-19. Release remains held.** The
[original Mac run](MAC-ZEUS-QUALIFICATION.md) and all Windows evidence
remain tied to their original binaries.

The isolated worktree started at `30e4b9a7875fc6402efe9fc17766b7c159145e24`.
The previous transfer candidate was `44ea49de07ea1bb4fc4fd7d95049852cf79a86d3`.
The new local Release executable has SHA-256
`9054260feea07d95b69e005bd6d4e423cc617799d6b1e2b3c2d6008db4196d9a`.
Private evidence lives in `build/zeus-fix/`. The source and test patch is
`evidence/pages-changes.patch`. The initial path probe, diagnostics and three
intermediate pilot rounds are in `path/`, `evidence/` and `native/`.
The first full revision is in `final/`. The revised worker build is in
`rerun/`. The final local build and measurements are in `source/` and
`pages/`. The worktree product and the submitted source agree. The only
differences between the two starting commits were documentation.

## What changed

Live supplied no VST3 project path during state restore. On a warm open
the document window had no URL yet. On a cold launch only the splash
screen was visible. The first window-based attempt missed that case.
See `path/host.log`, `native/cold-playing.ax` and `evidence/url.log`.

On macOS, after a missing collected reference in Live, a main-thread timer
waits up to 50 polls for the Set URL. It tracks the original document window
or waits for a single eligible window during startup. It tries only the local
`.als` parent directory. A later import, changed media at the saved path,
an ambiguous window or a missing document URL prevents automatic relinking.
The existing worker verifies the relative path, file bytes and decoded
identity before publishing a relink. This preserves capture and avoids
restarting the working engine. No folder scan or preference write is involved.
Recovery can complete after state load. Allow it to finish before rendering.
Keep manual folder selection available for nested Sets and other hosts.

Profiling the sustained S01 source showed repeated widening of the same
stereo samples in overlapping sinc windows. On arm64 the reader now reuses
those samples at half, unity and double speed, preserving tap order and
the original normalization. Setup exercises the new paths in both directions.
Stopped blocks with no pending sound, automation or control work can clear
the outputs and advance the gain ramp without running the per-frame mixer.
Four historical idle misses started within about four microseconds of one
another. The traces do not establish why those calls stalled.

The Live diagnostic profile also found the worker repeatedly encoding
complete state during uninterrupted playback. The worker now reconciles
outstanding revisions, including safety resets, while saves and edits
continue to consume the latest complete snapshot. The audio producer
can coalesce unread snapshots. The 5 ms service interval has not changed.
The earlier six-second CPU profile sampled state encoding repeatedly.
No state encoding samples appeared in the matching worker retest. See
`final/timing/diagnostic.txt` and `rerun/timing/diagnostic.txt`.

During the worker retest, callback spikes coincided with bursts of process
page faults. The macOS worker now requests residency of complete pages
strictly within each verified PCM allocation. This avoids locking shared
edge pages. The limit is 16 MiB per asset and 64 MiB across all instances
and generations of the loaded module. Requests above either cap, or refused
by macOS, fall back to ordinary playback. A partial failure rolls back
earlier successful locks. The worker unlocks before reclaiming the PCM,
after audio acknowledgement and release of outstanding leases. No preference,
system limit or processing-thread scheduling policy changes.

## Automated checks

The new gain-ramp and deferred-recovery tests first failed with the new
entry points stubbed. Both passed after implementation. The sinc tests
compare forward and reversed integer and float reads to the scalar oracle
with exact equality. See `evidence/red.log`, `green.log`, `refine-tests.log`
and `green-final.log`.

A setup spy still expected one forward half-speed preparation. It failed
the first full run and now requires both directions at three pitches, two
reads each, with no extra reads in processing. The worker regression first
failed on unconditional refresh. It covers 64 coalesced blocks, an immediate
save and acknowledgement of the next edit. **88/88 Release tests passed**
on both the worker and final builds. See `evidence/release.log`, `prep-green.log`,
`release-final.log`, `worker-red.log`, `worker-green.log` and `worker-release.log`.

The new ownership test failed with a stub, then passed with bounded
reservation, simulated refusal on channel two, rollback, repeated release,
and concurrent reservation limits. A separate native probe verified
`user_wired_count` went from 0 to 1 and back to 0 on both stereo planes
for the 30-second input size. This is a platform check. It does not
establish that every allocation in Live was resident. See
`evidence/pages-{red,green,platform,release}.log` and `residency/verify.cpp`.

The Windows replay passed ten 16-bar passes, each with 512 decisions and
1,536,000 stereo frames. Both the product and external timing wrapper
passed 47 SDK validator tests each. The four short direct and wrapped
renders matched byte for byte. See `evidence/pages-replay.log` and
`pages/timing/{test,product-validator,validator,overhead}.log`.

The 100-second S01 SDK render used 48 kHz and 128 frames. Three runs each
of the old and new bundles gave median total process CPU times of 4.129
and 2.530 seconds respectively, a 38.7% reduction. All six full WAVs had
SHA-256 `3f63bcbffc309557801e92ba7ffbfefcb07735bc0caa999ef152a3ce11896aff`.
See `bench.py` and `evidence/pages-bench.log`. An earlier trial attempted to
reuse an exclusive output path and stopped. The final trial used a fresh
temporary directory per render. This measures offline work only.

## Native Live recovery

Live Suite 12.4.17 on Apple M2 Pro mapped the verified executable at
inode 167237908 in PID 58264. See `pages/loaded.log`. On cold launch all
six tracks in the unmodified Zeus copy had signal before any editor
opened. See `pages/cold-playing.ax`. The library configuration pointed to
the separate disposable Test Library.

All 17 project-relative references recovered with no explicit selection
or editor open. The two library references used the configured root. These
were disposable copies of the four original Windows Sets. No Mac Save As,
patched Set state, manually relinked version or historical render was used
as an export input.

| Windows Set | Collected | Library | 16-bar exports | Passing stems |
| --- | ---: | ---: | ---: | ---: |
| Zeus | 6/6 | — | 10 | 60/60 |
| Windows Control | 1/1 | — | 10 | 10/10 |
| Windows Six Formats | 6/6 | — | 10 | 60/60 |
| Library Recall | 4/4 | 2/2 | 10 | 60/60 |

Each render followed a new Set load. Live used 120 BPM, 1.1.1 for 16 bars,
Selected Tracks Only, stereo 48 kHz float32 WAV, no returns or main effects,
loop processing, normalization, dithering, mono conversion, analysis,
MP3 or video. The kit's original `check-pass.py` compared all 190 stems at
the unchanged peak limit of `1e-5`. 170 matched exactly. All 20 Zeus MP3
comparisons, including Library Recall, had the same maximum absolute error
of `8.373611308e-06`. No alignment, trimming, normalization or gain change
was applied. After comparison, identical APFS storage blocks were shared to conserve
space. Verification required every file to retain its original SHA-256,
including its own WAV header.

See `pages/rounds.log`, `*-confirmed.ax`, `*.compare`, `*.hashes` and
`audit.log`. The earlier manual recovery evidence remains separate in
the [baseline report](MAC-ZEUS-QUALIFICATION.md).

With a collected file removed or replaced by another valid recording,
only its track went silent. The wrong nested library file silenced Direct
despite a correct duplicate elsewhere. Taking the whole library offline
silenced Direct and Portable while all four collected tracks continued.
All six tracks returned in each restored Set. See `pages/negative.log` and
`negative-*.ax`. These are meter checks. The previous library preference
was absent and the temporary file was withdrawn. Live's Main, analysis
and MP3 options were restored.

## Listening

No independent listening verdict was collected in this retest.

## Sustained timing

Every nonzero callback, including idle, must be strictly under 16,000
ticks at 125/3 ns per tick. This is one quarter of 128 frames at 48 kHz.
Keep external call times separate from internal counters. The full runs
use 120 BPM with pitch automation, an independent Scarlett 18i8 USB
overload listener, and the same T092 wrapper and verifiers. CoreAudio
reported 512 device frames. The actual host callbacks had 128 frames.

### Final build with bounded PCM residency

**PASS for the measured 48 kHz / 128-frame deadline on this Mac.**
The two uninterrupted Live runs covered 3,379,354 playback calls and
12,507 idle calls. All 3,391,861 met the strict limit, inside and outside
the plug-in. No result relies on rounding or subtracting timer overhead.

| Workload | Seconds | Playback calls | Idle calls | Longest playback | Longest idle | Misses |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| One instance | 1,802.62 | 675,982 | 2,175 | 340.125 µs | 190.333 µs | 0 |
| Four instances combined | 1,802.25 | 2,703,372 | 10,332 | 343.958 µs | 188.375 µs | 0 |

Each instance reached 24 simultaneous voices and processed 15,000 blocks
with parameter changes. Each of the four processed 675,843 playback calls.
One changed sample generations during playback. All five stopped and final
report pairs matched. Counts, histograms and timebase reconciled without
lost, invalid or overflowing entries. The 100,000-pair empty harness
measured a maximum 405 ticks outside its internal timer. The native
comparison used the entire outer call. The independently measured device
route was stable with zero overload notifications.

**Continuity observation.** The replacing instance produced six consecutive
silent blocks (16 ms) beginning at 31.232 seconds during the generation
change, when the voice count fell to zero. The other three instances and
the single run had no silent playback blocks. The earlier transfer
baseline also had silence at replacement (14 blocks). No callback missed
in the final runs. This leaves the audible effect of the handoff open.
No independent listening or end-to-end dropout clearance is inferred.

See `pages/timing/reconciliation.log`, `handoff-review.log`, `overhead.log`
and the `single01` and `four01` subdirectories there. Each contains the
mapped modules, raw records, two snapshots per instance, process counters,
route observations and verifications. The wrapper source, single-instance
verifier and four-instance checker matched the original files exactly.
The probe loaded the candidate from the isolated build, verified against
the product installed for the transfer tests.

The final single run still saw a burst of 8,668 process faults in one
second without a deadline miss. The four-instance run had fewer faults
than the previous attempt. Workload and memory pressure varied between
runs. The observed passes do not prove that pinning alone eliminated
the earlier stalls or guarantee deadlines under every system load.

### First revision before worker change

SHA-256 `80cfa95e160ba36d6edc7cfc63d69f674900e2a6fadea2c3afcdef8b84845bc2`.
All 190 stem comparisons passed. The complete timing attempts failed.

- `final/timing/single01` recorded a 743.04 µs playback miss at 1199.616 s.
  The raw file later stopped growing under disk pressure. Only 479,982
  of 548,340 records were retained. The run was stopped and remains
  incomplete. The timing failure preceded the trace interruption. Generated
  test binaries were archived and verified before freeing disk space.
- `final/timing/single02` completed 676,069 playback calls with no playback
  misses. The longest was 664.08 µs. One external idle call took 2,038.75 µs.
  The internal counter reported no miss. The external failure still counts.
- `final/timing/four01` completed 676,130 playback calls per instance.
  There were five playback misses and zero idle misses. Three misses
  started within 3.84 µs at frame 72,076,800. The fourth instance took
  183.8 µs at the same position. Two other isolated misses occurred at
  frames 42,089,472 and 46,718,336. None of the five had incoming
  parameter changes. The longest took 863.125 µs. See `coincidence.log`,
  `misses.log` and `analysis.log` in the run directory.

These are measurements of elapsed time. They do not identify a scheduler
stall, a particular device or disk activity as the cause. The static S01
benchmark above omits Live's pitch ramps and cannot establish callback
timing under automation.

### Worker revision before PCM residency

SHA-256 `d5aa216f57c69276ce66cbe85f779acbb1dff4a692a040055bfb909663f8970d`.
The 190 stem comparisons passed. Both timing attempts failed. Live
reached 24 voices per instance, no idle calls missed and the Scarlett
observer reported no overloads.

- `rerun/timing/single01` recorded 676,056 playback calls and two misses
  at 601.6 and 1083.387 s. Maximum 908.958 µs.
- `rerun/timing/four01` recorded 675,835 playback calls per instance and
  15 external misses at six positions, including 14 internal misses.
  At 547.469 s the longest external call took 34.495 ms and the next
  callbacks started about 37.45 ms later on all four instances. Source
  replacement completed once. None of the missed positions coincided
  with the earlier revision's misses.

The observer read process task counters every 30 s. The single-instance
miss intervals included 15,525 and 1,854 faults. The first simultaneous
four-instance misses coincided with 22,344 faults and a 415 MB decrease
in resident memory. There were no disk page-ins reported in those
intervals. These are process-wide observations, without a thread or
memory address attribution. See `faults.log` in each directory. The
next run samples these observer counters once per second for finer
correlation. The callback clocks, comparison rules and thresholds remain
unchanged.

## Restoration and release scope

Live exited after restoration of the Scarlett 44.1 kHz and 128-frame
settings. The original system bundle matched the prior backup byte for
byte and passed signature verification. Its executable SHA-256 is
`1501fb594ca1b4a25006c660c73510b98c68cb108303f67fe515d4173f01797d`.
The timing wrapper is no longer installed. The library preference is
absent as before the run. All 51 kit entries and 21 original working-copy
files verified after the tests. See `evidence/restore.log`, `kit-restored.log`,
`live-restored.log`, `pages/device-44100.ax` and `pages/export-restored.ax`.

This retest covers macOS automatic project recovery and the two affected
deadline workloads. It does not qualify other buffer or rate combinations.
Windows has not been rebuilt from the new source. The other outstanding
gates in the original Mac report remain open. No tag or publication.
