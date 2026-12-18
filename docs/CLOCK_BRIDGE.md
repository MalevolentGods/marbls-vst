# Basic Host clock bridge

The bridge adapts timing from the pinned Cobbles `Sequencer`, with the same
32,000 Hz, five-frame calls, preserved two-native-frame gate alignment and a
32-frame delayed-result queue. The unchanged scheduler is compiled only as an
oracle; no MIDI output behavior is inherited by the instrument bridge.

| Host rate | Fixed delay D in host samples |
|-----------|-------------------------------|
| 44,100 | 7 |
| 48,000 | 8 |
| 88,200 | 14 |
| 96,000 | 15 |
| 176,400 | 28 |
| 192,000 | 30 |

A native tick n is sampled at host frame ceil(n * rate / 32000). Integer 128-bit
products compare the counters and recover the fractional position without first
converting the absolute sample counter to double. PPQ uses the caller's value at
that host frame plus the negative fractional host-frame offset times beats/sample.
The generator receives parameter values from the completion of each five-frame
call. Each result is delivered at its tick's sampled host frame plus D. Host rates
are all above 32 kHz, so each host sample admits at most one tick and one result;
there is no callback catch-up loop. Overflow or invalid derived time suspends and
flushes the bridge with a latched fault.

Deliveries expose X1/X2/X3/Y, raw t gates and their rising transitions. X-dependent
noteGates do not trigger Host playback. The bridge has no lane-enable or voice-limit
input: a discarded playback request cannot skip generator time. An absent output
sink still advances the complete generator and previous-gate state.

`prepare` constructs the seeded initial baseline off audio. `start(true)` copies
that baseline into constructed runtime storage, invalidates Host phase and rebases
counters; `start(false)` retains the evolving generator and rebases timing. Neither
receives or changes the current controls. `stop` flushes partial input and delayed
results; stopped calls do not advance. Zero-frame spans change nothing. The later
host adapter owns start/seek/loop decisions, full capture baselines, MIDI and safety
release of actual voices. These are not qualified by the basic bridge tests.

## Owned continuation and application

`RuntimeEngineState` is an opaque fixed array of native scalar slots. Only a live
MarblesEngine can populate it. It has no exposed byte/length setter or wire decoder.
The existing field visitor copies values and rebinds sequence self-pointers while
leaving each destination's RNG stream attached to its own generator. Applying this
state does not parse host bytes, allocate, reseed, initialize objects or share mutable
engine storage. External field archives still undergo complete off-audio staging
validation before a runtime state can be captured from the staged engine.

`BridgeContinuation` carries that owned engine copy and the clock value graph,
including partial PPQ/flags and every queued result. The caller provides an owned
snapshot slot. Capture has one processing owner; it is not a concurrent read API.
`resume` is a non-processing transaction that verifies rates, counts, counter/grid
consistency, queue completeness/order/due times and finite fields before replacing
state. Its initial restart baseline stays the separately prepared instance baseline.
Full state/capture/media handoff remains assigned to later tasks.

## Evidence

T017 records the original scheduler characterization and independent candidate red
failures at all six rates. T018 compares exact raw frame values and onsets for all
seven models and rates, fixed blocks 1/7/64/128/512/65536, seeded variable blocks,
zero calls, partial snapshots, stopped/restarted streams and discarded deliveries.
The tests also shift counters beyond 2^53 while keeping controlled musical inputs,
and compare the exact shifted deliveries. This exercises integer precision without
pretending to run for millions of years. Derived tempo overflow was reproduced and
fixed with a retained regression. Guarded processing/runtime copies are checked;
these headless tests do not establish native PDC, audio quality or SR-009 timing.
