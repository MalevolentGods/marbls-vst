# T096 — complete SDK callback audit

Status: PASS for the current development source, revalidated on 2026-12-08 in
T096. The source inspection and callback
guards below do not establish native deadlines or final-candidate qualification.

The audited roots are `Vst3Processor::process` and `setProcessing`, including entry/exit
timing, failure silencing, snapshot publication and optional qualification observers.
The independent harness scopes surround their complete virtual calls. Production
callbacks do not call the import/decode/state-stream/UI/service polling APIs.

| Reachable work | Bound and ownership |
|---|---|
| Descriptor checks and failure silence | At most the host's prepared maximum, itself <=65,536 frames, two output channels. T080 canaries cover both sample sizes, 129 and INT_MAX after 128-frame setup. |
| Safety and commands | Atomic latches; at most two reset-target acquire attempts; at most 32 accepted commands and 32 auditions per block. Failed target acquisition silences/defer-retries on a later callback. |
| Restoration | Takes one already validated/prepared coordinator publication. Fixed patch/runtime copies and generation handoff; no decode, file access, shared_ptr destruction or worker wait. |
| Automation admission | At most 64 unique known headers. Safety first, at most 960 shared points/groups after carried clocks; fixed 64-way selection, one lookahead per known queue. Unknown/duplicate/header floods fail silent before unbounded enumeration. |
| MIDI admission | At most 2,880 SDK entries and 960 groups. Equal timestamps fold final lane velocity; distinct groups remain ordered. Every SDK read occurs before the sample loop. Excess is reported. |
| Native bridge | 32 delayed frames; five-sample native groups; at most one 32 kHz tick per host sample at supported rates. FIFO has 960 entries and consumes no allocation. Queued lateness is measured separately from D. |
| Generator/mapping | Fixed original generator arrays, three lanes, bounded slices (<=64), private RNG state. Transport/cycle arithmetic uses no per-sample allocation or unbounded replay. |
| Rendering | 24 fixed voices, each with <=560 sinc taps per output frame and at most two channels; immutable source extents, bounded ramps/envelopes, finite saturated stereo output. |
| Completion snapshots | Fixed trivially-copyable patch/engine/endpoint data. Three-slot mailboxes try each slot once; no retry spin. Completed state and display coalesce only unread snapshots. Timing includes native field capture and slot copies. The coordinator encodes engine archives off audio during refresh. |
| Assets | Two generation-tagged slots. Callback borrows/activates/retires/acknowledges with bounded lock-free operations. Worker alone resets owned PCM after acknowledgement and lease release, or explicit quiescent shutdown. |
| Timing | One processing producer, fixed 4,096 samples, 65-bin histogram and lock-free counters. No producer wake/lock/wait. Overflow increments loss. The independent monitor is the sole consumer. |
| Observer | Absent by default; registration is rejected while processing. Qualification observer uses bounded preallocated storage and records overflow. Its invocation remains inside callback guards/timing. |
| setProcessing | Bounded runtime/latch reset, voice clear, acknowledgements and display publication. Worker cancellation/join and thread destruction occur only in terminate/destruction after host-established quiescence. |

Ownership inspection covers `SnapshotBroker.h`, the audio methods of
`StateCoordinator.cpp`, and `InstanceServices.cpp`. Coordinator admission/save/refresh,
asset preparation/reclamation, thread joins and mutexes are off audio. Pending readers
prevent coordinator reclamation; epochs reject stale releases. No callback invokes
`shared_ptr` ownership operations or destroys a sample. The decoder and collector may
block their worker, but cannot stall the separate timing monitor or processing thread.

Memory accounting retains the 108 MiB fixed service/runtime allowance and 512 MiB
decoded-asset ceiling, with 768 MiB steady / 1.5 GiB replacement reservation limits.
The added MIDI/event/timing storage is fixed; there is no allocation proportional to
host event counts. Allocation accounting controls are automated evidence, while actual
native process attribution/peak pressure remains T094. No bound implies a timing pass:
the maximum tap/voice workload, 64-way admission, snapshots, capture and diagnostics
must all be included in the native measured candidate.

The guard library intercepts the documented allocation/free/lock/wait/file/network
surface and has negative controls. UI and APIs outside that surface still require
source inspection. Debug/Release use Darwin interposition; sanitizer builds use the
explicit-hook variant, as recorded in `docs/REALTIME_DIAGNOSTICS.md`. Do not combine
their coverage claims or use sanitizer timings as performance evidence.

Reinitialization after terminate constructs a fresh service, runtime and registration
off audio. Retained old services stay closed; reconnecting the controller resolves the
new registration. No thread construction, cancellation or join enters setProcessing.
The SDK preset-container regression and full validator exercise this lifecycle reuse.

The 2026-12-08 T095 run records all 72 Debug and 72 ASan/UBSan suites and five separate
TSan concurrency suites passing, including clean guarded SDK paths for imports,
state handoff, safety, detach and concurrent diagnostic polling. Its detailed logs
retain the passing instrumentation negative controls. All 83 audited non-UI runtime
and guard files match the earlier audit; T088's 600 long render comparisons and T089's
frozen bundle evidence retain their historical scope. The current Release build also
passes signature verification and all 47 pinned SDK validator tests.
Native T092/T093 still require every callback strictly below the unrounded quarter-block
deadline with no missing samples and accounted instrumentation overhead.
