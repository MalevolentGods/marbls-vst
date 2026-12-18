# Callback diagnostics and qualification boundaries

`RuntimeDiagnostics` has one processing owner and one off-audio drain owner. The
4096-record SPSC ring, 65-bin tick histogram, maximum and entry/completion/loss/error
counters are fixed storage. A full ring drops a record and increments loss; it never
waits for the consumer. No formatting, allocation or logging occurs there. Stats
can be polled for telemetry, but acceptance compares them only after producer
quiescence and after the consumer has drained the queue.

`TimingAssessment` independently recomputes ordinal continuity, histogram and maximum.
Missing ends, duplicate ends, omitted drained records, overflow, bad clocks/rates and
invalid durations invalidate a run. Zero-frame notifications and setProcessing are
counted, but are not nonzero audio callbacks with a block deadline. An empty run
cannot pass. An instrumented full SDK entry starts immediately before its virtual
call and ends after it returns; host buffer preparation and setActive are outside.
The scope also covers setProcessing(true/false), including harness destruction.
Its probe is caller-owned and must outlive the last such entry, or be detached first.

The product also instruments its own `process` and `setProcessing` bodies. These
records include fault returns and output silencing, and use the same fixed ring and
strict assessment. Each PluginSession owns a separate off-audio monitor so decoder
I/O and editor closure cannot suspend draining. The producer never wakes or waits
for it. `timingReport()` distinguishes sample completeness from deadline success;
the editor exposes lost/invalid records and missed deadlines. A live snapshot is
not an acceptance record: stop processing and allow the final drain first.
Product timing reads the end timestamp before publishing the timing record, so
native instrumentation overhead must include that publication cost separately.

Deadline acceptance is evaluated off audio with an unsigned 128-bit integer comparison:

```
4 * durationTicks * timebaseNumerator * hostRate
    < blockFrames * timebaseDenominator * 1000000000
```

The supported rate/frame bounds keep both products within 128 bits. Durations
exactly at the rational threshold fail. Display-rounded microseconds are irrelevant.
Clock calibration is prepared with mach_timebase_info; callbacks read
mach_absolute_time. The measured platform tick is 125/3 ns. Very short empty calls
can therefore measure zero ticks; this does not establish zero overhead.

## Guard coverage

The test-only shared library uses Darwin dyld interpose tuples for C allocation,
C++ allocation through malloc, zone allocation/free, pthread/unfair locks, waits,
file and socket entry points listed in `tests/support/RealtimeGuards.cpp`. It keeps
16 fixed thread-owner records, not lazily allocated thread-local storage. Nested
scopes are supported. Exhaustion increments an error and invalidates acceptance.
Calls on worker threads outside a scope do not count. UI and any API outside the
listed interposition surface require an explicit audited `forbidden` hook; this
is not a claim of intercepting every possible OS call or raw syscall.

Real allocation/free, pthread lock, nanosleep, invalid-descriptor read and invalid-domain
socket calls inside a mock SDK processor are the negative controls. No recording or
external network is accessed. The harness wraps the actual product factory in the
SDK integration suites.
The guards must remain enabled around the complete product entry for callback audit.
Source review is still required for APIs outside the enumerated interception surface.

The interposer design follows Apple's [dyld runtime bindings](https://github.com/apple-oss-distributions/dyld/blob/main/dyld/DyldRuntimeState.h)
and [development interposing policy](https://github.com/apple-oss-distributions/dyld/blob/main/doc/PrebuiltLoaderSet_Policy.md).
The owning image can call the original symbol. Actual negative controls must be
rerun when changing OS/toolchain/binary identity rather than assuming interception.

## Build separation and overhead

Debug/Release builds use actual Darwin interposition. ASan+UBSan and TSan own their
interception layer; combining it with this dylib caused startup segfaults. Retained
T016 conflict logs are diagnostic evidence, not sanitizer passes. Sanitizer presets
now omit the system interpose tuples and test explicit hooks with the same registry,
SDK scopes, counters and SPSC code. Their logs identify that limited mode. All three
instrumentation tests pass in all four presets after that separation.

`timing_overhead` measures 100,000 empty direct-SDK entries, with and without the
probe, plus timer pairs. It drains outside the measured calls and checks complete
counts and clean guards. T016 retains separate JSON distributions and binary hashes.
The observed Release probed full harness call had median 41.6667 ns, p99 83.3333 ns,
maximum 458.333 ns; its unprobed median was below one tick. These are an empty fixture,
a short run and a development interposer, not product SR-009 or native Live evidence.
Sanitizer measurements are diagnostic only. Guard setup and timing record publication
surround the internally measured SDK duration; the outer harness-call distribution
includes them. Future native qualification must account for instrumentation overhead,
complete counts, actual concurrent workloads and its exact candidate build identity.
