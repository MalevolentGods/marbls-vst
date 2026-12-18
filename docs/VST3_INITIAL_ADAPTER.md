# Initial direct VST3 adapter

The factory creates the fixed processor/controller classes through the pinned
Steinberg SDK. It exports an Instrument/Generator with no audio inputs, one main
stereo output, one event input and no event output. The controller exposes all
55 stable parameter descriptors with physical/normalized enum conversion.
`kDistributable` is absent. T035 adds an explicit same-process message handshake
that works through SDK connection proxies; no global registry holds processors
or samples. See [the editor integration](IMPORT_EDITOR.md) for the Cocoa view and
remaining native/remote-host limitations.

`PluginSession` owns one worker, the import service, asset slots, coordinator and
safety latches. It receives an initial private seed off audio. The processor owns
shutdown even if a controller still retains a service reference. After host/audio
quiescence, shutdown cancels preparation, joins the worker and reclaims ready,
active and retiring assets on that worker. New requests then reject. Editor/view
references do not own the worker lifecycle. The fixed reservation is 108 MiB
(96 MiB services plus 12 MiB runtime/table allowance), in addition to the existing
per-asset preparation reservations. Native process-memory accounting remains T094.

The audio runtime owns the bridge, current patch, 24 voices and a fixed 960-point
input array. It consumes at most 32 commands, activates already prepared asset
handles, releases older-generation voices and acknowledges retirement once none
remain. It processes directly into the host buffers in both sample sizes. No
callback-sized storage, decoder call or shared-pointer operation enters process.
`setProcessing` only clears bounded transient state and updates latches.

Normal `process` and `setProcessing` calls are wrapped in real API interposition
in Debug/Release. ASan/UBSan and TSan use their compatible guard mode. Full-queue
sorting uses a heap-free sort with explicit input order for ties. Malformed
channel counts are checked before reading channel-pointer entries. Invalid
blocks clear at most 65,536 valid supplied output frames; an inconsistent sample
format is never used to reinterpret the prepared buffer type. Valid setup recovers
from the fault latch. Exceptions from host callback interfaces are contained;
that external throwing-host case is separate from normal-path allocation guards.

Host start/stop, bypass, Panic and context loss have initial safety handling.
Panic wins over a simultaneous initial Host start and pending asset publication.
Latency/tail getters use atomic reports rather than reading mutable bridge state.
The bridge's complete native engine plus owned partial timing state are published
into existing snapshot slots; getState serializes the coordinator mirror off
audio and includes reference/identity information, without audio payload. Saved
normalized endpoints match delivered parameter values.

T026 retains 18 missing-behavior failures, with fixed-ID/bus characterization
separate. T034 additionally retains regressions for allocating sort, concurrent
latency queries (TSan), same-entry Panic, malformed pointer-array length (ASan)
and saved endpoints. All nine affected executables pass in all four presets.
Tests use deterministic two-second stereo WAVs in owned temporary files and make
no audio-device output. They call the actual factory, connection, lifecycle,
processing and state interfaces, including float/double equivalence and source
preservation.

This is the initial US1 adapter. Continuous automation is still stepped pending
T078/T083; full editable lane mapping/pan/smoothing, MIDI grouping, capture,
transactional host restore, discontinuity/loop handling and complete diagnostics
remain their later task gates. setState currently rejects restoration rather
than publishing an incomplete patch. Live UI/scan/import/listening,
sustained callback deadlines and release packaging remain open. These tests do
not establish a complete plugin or release claim.
