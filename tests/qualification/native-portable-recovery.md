# T075 — native portable and external-reference recovery

For operator setup, trial settings, evidence collection and safe failure-case
limits, use the [human fresh-environment walkthrough](portable-recovery-human.md).
It records the current development candidate separately from historical T089.

Status: **PASS by user report, 2026-12-08; supporting artifacts unavailable.**
The user reported all trials and additional failure/recovery cases successful,
then destroyed the environment and explicitly accepted the task without artifacts.
See the report and limitations.
The procedure below remains the reference for reproducible future validation.

Listener: **oberon**. Use the tested T089 recovery candidate in
`evidence/native/candidate/manifest.json`; verify the installed executable and source
hashes against that manifest before running trials. The older US3 preview is not
the recovery candidate. Record the verified hashes, Live/OS versions, audio
device/driver, rate/buffer and session timestamps in `evidence/native/us4-portable/`.
T089 bundle validation and T072–T074 automated recovery results do not complete
this native procedure or establish the clean environment required below.

Use the plan's named native arm64 Live/macOS target. Record how the installation is
clean: fresh isolated host environment, no previous MARBLS media library or
sample caches, and only the candidate installed. If that environment is unavailable,
leave clean-install qualification PENDING/BLOCKED. Running the automated harness or
opening another track in the existing Live session does not establish this condition.

Use isolated generated int32 and float32 fixtures and authorized listening copies.
Do not rename, move or edit files in the user's music collection. Make sources
unavailable by moving only qualification-owned copies outside their saved paths.
Store a row per trial with source/playable identities, sample storage, captured and
working settings, capture status, file/reference paths, Set/preset hashes, observations
and links to render comparisons. A missing measurement remains PENDING.

1. Establish external-reference behavior in an isolated Set. Import a qualification
   copy, select a recognizable region/slice count and lane settings, capture, then
   change working controls. Save the Set and quit/reopen Live. Record restored
   waveform, working controls, capture availability and matching sound. Inventory
   owned output directories before/after normal import/save; only explicit portable
   save or collection may create a permanent media copy.
2. Save while Capture is pending, followed by an accepted control edit. Record the
   actual pending state and ordering; if the boundary completes too quickly to
   observe this, leave that scenario pending. Reopen the saved Set and verify the
   pending action completes once and the later working edit remains. Do not infer
   pending-action coverage from an ordinary completed capture.
3. Run ten separate portable trials, alternating int32 and float32 fixtures. Vary
   region, slice count, lane levels, transpose, length, direction, memory and clock
   choices; retain a capture distinct from the working controls. Record the baseline
   before selecting **Media → Save portable preset...**. Saving must leave the
   current reference and musical state unchanged.
4. Make each trial's original copy unavailable, then load its `.marbls` in a fresh
   instance using **Media → Load portable preset...**. Verify Portable reference,
   waveform, working/captured controls and Reset behavior. Save/reopen that Set with
   the original still absent. Start playback immediately on reopen; no manual import,
   extra callback or arbitrary wait may mask host restoration readiness. Compare
   aligned reference/recovered audio (error ≤1e-5), decision/timing evidence where
   available, and exact working/capture values. Listen for changed sound or missing
   opening frames. Headless results alone cannot fill a native trial row.
5. In separate owned external-reference Sets, remove the source copy and reopen:
   Missing Sample must be silent and retain geometry/controls/capture. Modify another
   source copy and reopen: Changed Sample must remain silent. Try a wrong relink:
   it must reject without changing the retained patch. Relink the matching copy and
   verify identity and recovered sound; Replace intentionally starts a new source
   and invalidates the old capture.
6. Corrupt/truncate copies of a preset and a saved plug-in state using the documented
   format/harness, retaining untouched controls for comparison. Native loading must
   report failure without destroying the prior valid patch. Do not edit a user's
   production Set or claim native corrupt-state coverage from a harness-only run.
7. Test canceled choosers, canceled jobs and existing `.marbls` destinations. Declining
   **Replace file** preserves the old file; accepting replaces only that reviewed
   destination. Record hashes before/after and any retained-backup warning. Use an
   isolated constrained test volume for disk-full/interrupted-write scenarios; never
   fill the user's main volume or terminate unrelated processes.

Pass T075 only when all ten native rows and the required recovery/failure scenarios
have observed evidence. Record limitations separately from failures. Offline/freeze
parity remains T088/T091; native project collection has its own T076 record.
