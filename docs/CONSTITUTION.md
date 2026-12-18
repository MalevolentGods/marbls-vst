<!--
Sync Impact Report 1.0.0 -> 1.0.1 (2026-12-17)
Maintainer-approved product rename to MARBLS. No principles or obligations
change. Retain the current checkout path, existing VST3 identities and saved
data for validation. Update the active host and media contracts and guides.
No template changes required.
-->

<!--
Sync Impact Report
Version change: unratified placeholder template -> 1.0.0 (initial adoption)
Modified principles:
- Placeholder principle 1 -> I. Musical Control and Repeatable Exploration
- Placeholder principle 2 -> II. Source Preservation and Recoverable Sessions
- Placeholder principle 3 -> III. Bounded Real-Time Audio Processing
- Placeholder principle 4 -> IV. Explicit Audio Import Compatibility
- Placeholder principle 5 -> V. Test-Driven Behavioral Development
Added principles:
- VI. Native Host and Listening Qualification
- VII. Separated Components and Traceable Reuse
Added sections: Product and Technical Boundaries; Development Workflow and Quality Gates;
concrete Governance policy.
Removed sections: None; template examples and placeholder text replaced.
Template synchronization:
- ✅ updated: .specify/templates/plan-template.md
- ✅ updated: .specify/templates/spec-template.md
- ✅ updated: .specify/templates/tasks-template.md
Other reviews:
- AGENTS.md reviewed and preserved unchanged.
- .specify/templates/commands/ is absent; no command templates to update.
- No feature plan, README.md, or docs/quickstart.md exists yet.
- Generic constitution-template.md retained as the initialization template.
Follow-up TODOs: None. Feature choices, exact dependency pins, platform versions,
resource budgets, and qualification fixtures belong in the first specification and plan.
-->

# MARBLS Constitution

## Core Principles

### I. Musical Control and Repeatable Exploration

The plugin MUST turn imported audio into user-directed musical variations using the
controlled-randomness concept established by Cobbles and Mutable Instruments Marbles.
The user MUST be able to constrain variation, retain a useful pattern, and deliberately
resume its evolution. Every manipulation control MUST define its range, default,
musical effect, and relationship to timing and other controls in the feature specification.

Repeatable behavior MUST define the inputs needed to reproduce it: sample content,
parameters and automation, generator state, transport position and tempo, incoming MIDI
when used, and processing configuration. Pattern capture and restoration MUST account
for every random source affecting the promised result, including modulation or playback
decisions outside Marbles' Deja Vu memory. Any intentionally evolving state MUST be
identified to the user. Random state MUST be isolated between plugin instances.

Tests MUST distinguish repeatable musical decisions from audio comparison tolerances;
cross-platform bit-identical audio MUST NOT be claimed without evidence. This makes
discovery usable in an arrangement and recoverable in a later session.

### II. Source Preservation and Recoverable Sessions

Import, analysis, slicing, playback, and preset operations MUST NOT modify or delete the
user's source audio or unrelated project files. Derived audio and caches MUST use separate,
owned storage. Export, if implemented, MUST use an explicit destination and MUST NOT
silently replace an existing file.

Saved state MUST be versioned and validated before replacing active state. Unsupported or
damaged state MUST produce a recoverable error without partially applying it. Sample
references MUST include content identity sufficient to detect changed or incorrect files;
paths alone MUST NOT establish identity. Missing samples MUST have a visible status and
a relinking workflow; unrelated audio MUST NOT be substituted silently.

The specification MUST define a portable sample collection, packaging, or embedding
workflow and distinguish it from external-file references. It MUST NOT assume the host
automatically collects files owned by a plugin. Import cancellation, decode failure, and
sample replacement MUST preserve the previous usable state until a replacement is ready.
Persistent writes MUST use a recoverable publication strategy and handle interrupted writes.

### III. Bounded Real-Time Audio Processing

Host stability and audio continuity MUST take precedence over feature count. The audio
callback MUST NOT perform file or network I/O, decoding, blocking synchronization, UI
work, application heap allocation or deallocation, or unbounded work. Sample loading,
analysis, cache preparation, and disposal of replaced sample storage MUST run outside it.
State transfer MUST have explicit ownership, bounded queues, and a documented overload
policy. Exceptions MUST NOT escape into the host.

The plan MUST set measurable limits for decoded sample memory, sample duration, active
voices or grains, event queues, and callback time under a declared workload. Oversized
inputs and exhausted budgets MUST fail or degrade according to a tested policy. Generated
audio MUST use the host's supported sample rate; a reused control generator's internal
rate MUST NOT become an accidental audio bandwidth limit.

Playback boundaries, parameter changes, reverse playback when provided, and sample swaps
MUST have defined envelope, smoothing, or crossfade behavior. Output gain and non-finite
sample handling MUST be bounded by explicit policies. Defaults MUST avoid uncontrolled
level accumulation, and the user MUST have a reliable way to stop generated sound.

### IV. Explicit Audio Import Compatibility

For each advertised Ableton Live version and operating-system target, import MUST cover
the audio formats and supported encodings in that target's published audio support matrix.
The feature specification MUST record formats, containers and codecs, channel counts,
sample rates, bit depths, limits, and platform differences. A prototype subset MUST be
marked incomplete; it MUST NOT silently redefine the requested compatibility goal.

The initial compatibility research MUST cover WAV, AIFF/AIFF-C, FLAC, Ogg Vorbis, MP3,
and the AAC/ALAC M4A/MP4 cases applicable to the selected macOS Live target. The matrix
MUST be checked against the selected Live version using
[Ableton's audio format documentation](https://help.ableton.com/hc/en-us/articles/211427589-Supported-Audio-File-Formats).
Support claims MUST be backed by representative files with verified decoded content,
duration, sample rate, and channel interpretation, plus malformed and unsupported cases.

The plugin MUST provide and qualify its own decoding path; being hosted in Live is not
evidence of decoder availability. Decoded audio MUST pass through a defined internal
representation and sample-rate conversion policy. File import, source tempo, pitch/speed
coupling, independent time stretching, and host-specific clip metadata MUST be treated as
separate contracts. No proprietary host processing equivalence may be implied without
an implemented and qualified integration.

### V. Test-Driven Behavioral Development

New or changed runtime behavior MUST follow red-green-refactor: write a meaningful test,
observe it fail for the intended reason, implement the smallest passing change, then
refactor while keeping relevant tests green. Bug fixes MUST begin with a reproducing
regression test. Reused behavior MUST have characterization or reference tests before
modification. Documentation-only changes require consistency validation, not artificial
runtime tests.

Tests MUST control seeds, clocks, transport, and fixtures. Coverage MUST include affected
DSP boundaries, import errors, state restoration, parameter extremes, sample replacement,
and host lifecycle behavior. Timing tests MUST exercise different host block partitions,
including zero-length and variable-size buffers where the adapter can receive them.
Audio assertions MUST state tolerances and the signal property being measured.

Red and green results, commands, and environment details MUST be recorded with the
feature's validation evidence. Native listening supplements these checks; it does not
replace deterministic regression tests.

### VI. Native Host and Listening Qualification

Every release claim MUST identify the tested plugin format, plugin build, OS and CPU
architecture, Ableton Live version, sample rate, buffer sizes, and workload. Automated
unit, integration, sanitizer, and render tests MUST be reported separately from native
host execution and human listening. PASS, FAIL, PENDING, BLOCKED, and justified
NOT APPLICABLE statuses MUST remain distinct. Missing evidence MUST NOT be called a pass.

Applicable native acceptance MUST cover scanning and loading, playback, automation,
start/stop/seek/loop behavior, bypass, save and reopen, missing-media recovery, multiple
instances, offline render or freeze, and audio-device reconfiguration. Listening MUST
cover audible boundaries, unexpected level jumps, pitch/timing behavior, and representative
musical material. Sustained workload checks MUST measure callback timing and observed
dropouts under the declared configuration. Throughput averages alone MUST NOT establish
dropout-free operation.

Required unresolved checks MUST block the corresponding support or release claim. A
development build can remain available with its incomplete qualification clearly recorded.

### VII. Separated Components and Traceable Reuse

Random/control generation, sample import and storage, audio rendering, persistent state,
host adaptation, and the editor MUST have explicit interfaces and ownership boundaries.
DSP and control behavior MUST be testable without opening the editor or Ableton Live.
The plan MUST give each component a named source location and document its thread context.

Cobbles and the upstream Marbles sources MUST be treated as reference inputs. Reuse MUST
record source revision, license notices, local changes, and reference-test coverage.
Intentional changes to generator semantics MUST be documented; the audio adaptation MUST
NOT be presented as exact hardware emulation merely because it shares source code.
Dependency versions and build inputs MUST be pinned in the implementation plan and build
configuration. Redistribution obligations and sample-fixture provenance MUST be resolved
before distribution. Work in this repository MUST NOT modify the sibling Cobbles project
or upstream source checkout without an explicit request covering those projects.

## Product and Technical Boundaries

- The product name is `MARBLS`. The product is an audio-producing
  sample manipulation plugin inspired by Cobbles' controlled randomness.
- The initial planning baseline is C++20, JUCE, CMake, and VST3, following the inspected
  Cobbles implementation. Ableton Live on Apple Silicon macOS is the first qualification
  target. The first plan MUST select exact dependency, SDK, OS, and Live versions; these
  defaults do not establish compatibility or inherit Cobbles' qualification results.
- Additional platforms or plugin formats require explicit scope and their own acceptance
  evidence. Builds MUST use plugin identifiers distinct from Cobbles.
- The feature specification MUST choose sample count, voice count, triggering modes,
  slicing and/or granular behavior, waveform editing, and the relationship between pitch
  and duration. The earlier feasibility examples are candidate designs, not fixed limits.
- Live-input capture, advanced time stretching, spectral processing, multi-output routing,
  and direct interpretation of host clip data require explicit feature scope. None is
  implied by the ability to import an audio file.
- Exact resource budgets, storage policy, and supported processing configurations MUST be
  settled before the affected implementation work. Local audio processing and source
  preservation MUST remain possible without uploading the user's recordings.

## Development Workflow and Quality Gates

1. **Specify**: Define the musical workflow, acceptance scenarios, import matrix, pattern
   recall contract, sample ownership, and measurable resource and audio requirements.
   Identify unresolved choices and exclude them from implementation until resolved.
2. **Plan**: Read this constitution and current feature specification. Pin dependencies,
   define component and thread boundaries, lifecycle behavior, resource limits, and both
   automated and native qualification procedures. Record each constitutional gate as
   PASS, FAIL, or BLOCKED with evidence or a design reference. A documented rationale is
   not an automatic waiver. Recheck after design and before implementation.
3. **Task**: Order behavioral tests before their implementations. Include recovery,
   format-fixture, real-time, regression, documentation, and native/listening tasks where
   applicable. Every task MUST identify its artifact or source path and acceptance evidence.
4. **Implement and review**: Preserve unrelated work. Follow red-green-refactor and review
   callback safety, sample ownership, state compatibility, and changed support claims.
   Update user documentation when behavior changes.
5. **Qualify**: Run relevant automated checks and declared native acceptance. Record
   limitations without weakening acceptance criteria. A release MUST have evidence for all
   claims it makes and matching source, notices, and sample attribution where required.

Existing `AGENTS.md` guidance remains in effect and MUST be read before work. Optional
commit hooks MUST NOT execute without explicit authorization. Commits, pushes, and
publication MUST follow the user's instructions; completing a Spec Kit command alone
does not authorize them.

## Governance

This constitution governs project specifications, plans, tasks, implementation, and release
claims. Conflicts MUST be resolved before affected work proceeds. Feature documents MUST
link requirements and validation back to the applicable principles; reviewers MUST check
conformance and record unresolved gates.

Amendments MUST state the reason, affected principles, compatibility and migration impact,
and required changes to templates and active feature artifacts. Amendments require an
explicit maintainer request or acceptance. Every amendment MUST update the Sync Impact
Report, version, and last-amended date; the original ratification date remains unchanged.

Constitution versions follow semantic versioning: MAJOR for incompatible removals or
redefinitions of governance or principles; MINOR for new principles or materially expanded
requirements; PATCH for clarifications that do not change obligations. Version 1.0.0 is
the first adoption, replacing an unratified template. This version is independent of the
plugin's release version.

**Version**: 1.0.1 | **Ratified**: 2026-11-29 | **Last Amended**: 2026-12-17
