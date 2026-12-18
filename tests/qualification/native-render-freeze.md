# T091 — Live real-time, export and freeze parity

Status: Accepted on 2026-12-14.
The user accepted real-time loop and seek checks separately from the linear
three-way comparisons. The procedure requires T089 and native recovery T075.

Create a new isolated Set using the final candidate manifest and owned fixture media.
Record Live/macOS/device versions, rate/buffer, fixed plugin delay D, host compensation
and export/tail settings. Use captured and subsequently edited working states, both
trigger sources and equivalent absolute automation/MIDI timelines. Include loop/seek
boundaries, Restart modes, short/long/reverse/repitched events and safety transitions.

For each case save/reopen, then start playback/export immediately after successful
state restoration. Do not add a manual wait to hide missing opening audio. Record
readiness and any host preparation calls. Obtain a real-time recording, offline export
and freeze/flatten output from copies of the same Set without overwriting originals.
Use an explicit start marker and the declared host compensation/tail policy to align
once; do not search for the offset giving the lowest error.

Compare all mapped event decisions and restart boundaries exactly, event times within
one sample and each aligned channel within 1e-5 below capacity. Record fixed latency,
maximum absolute audio error, missing/extra events, first/last nonzero frames and
trailing silence. Check no Host triggers continue during tail flushing. Separate
voice/input overload trials must retain bounded finite output and generator progression;
they do not use the below-capacity audio-equality claim.

Retain the isolated Set, saved states, owned audio, trace identity/hashes, comparison
script/version, declared alignment and per-case result in `evidence/native/us5-render/`.
If native trace extraction is unavailable, mark exact-decision acceptance BLOCKED;
audio similarity alone is not an exact-event pass. SDK parity T088 remains separate.

## External transport hypothesis probe

`make build TARGET=bundle_transport_probe` builds a separate SDK host that loads
the supplied VST3 bundle and saved processor state. It does not link the product
runtime or install a plugin. Use fresh destinations:

```sh
build/dev/tests/bundle_transport_probe /absolute/MARBLS.vst3 /absolute/state.bin 3264024 3264024 512 /absolute/continued.wav
build/dev/tests/bundle_transport_probe /absolute/MARBLS.vst3 /absolute/state.bin 3264024 384000 512 /absolute/stopped.wav
```

Arguments after state are total frames, stop frame, maximum block frames and
output WAV. The timeline is fixed at 48 kHz/120 BPM, valid tempo/PPQ from zero,
no events or automation. At the stop frame it clears `kPlaying` and freezes project
position, splitting a block when needed. Stop equal to total means no stop was
processed. Output is uncompensated stereo float32; stdout records counts, latency,
initial/final tail queries, nonzero bounds and post-release peak. The latter is
meaningful only when the run includes frames beyond stop + 50 ms + latency.
Invalid inputs and existing outputs are rejected; failed partial outputs remain
for inspection. Compare with a latency policy declared before rendering, never
search for an alignment. Retain bundle/state/tool/output hashes and stdout.

`bundle_transport_probe_tooling` tests the standalone host's boundaries and
output preservation. The 2026-12-08 replay evidence
matches complete native freeze caches to a continued-playback hypothesis and
verifies stopped/active-release controls. These supplied SDK flags are not native
host observations and cannot complete exact-decision or native tail acceptance.

### Saved continuation control

The external probe accepts optional trailing arguments `RATE_HZ FINAL_STATE.bin`.
Use fresh WAV and state paths. The probe reads component state after the final
callback and before stopping the harness. To compare a stopped state, include
stopped frames in the total. The snapshot alone cannot identify the host's
transport flags. See the fixed timeline comparison.
