# T090 — native Live lifecycle

Status: PENDING. SDK tests do not complete this procedure.

Use the final T089 candidate identified by `evidence/native/candidate/manifest.json`,
native arm64 Live 12.2.7 and macOS 26.6.2. Record the actual host/OS builds and
candidate SHA-256; a different environment is a separately identified result.
Installation requires explicit user authorization under the task execution boundary.
Use a new isolated Live Set and generated fixture media. Record the actual device,
driver/OS version, connection, clock, rate and buffer before playback.

1. Scan/load the candidate. Record processor/controller IDs, one stereo audio output,
   one event input, no audio input and no MIDI output. Open, resize, close and reopen
   the editor, including during import. Verify every control remains reachable.
2. Automate every current descriptor in `src/plugin/Parameters.cpp` (64 parameters,
   including per-lane polyphony and trigger modes). Exercise continuous ramps and
   stepped choices, same-offset bypass and triggers, live edits and saved automation.
   Record effective values, gestures and observed sample offsets with owned exports.
3. In MIDI mode, with transport stopped, send notes 36/38/42 on multiple channels,
   different velocities, simultaneous notes and adjacent distinct timestamps. Verify
   enabled lanes, final duplicate velocity, no note-through and no extra t-gate audio.
   Note-offs do not shorten sample events. Record backlog separately from fixed D.
4. In Host mode vary tempo, Start/Stop, seek, loop across buffer boundaries and use
   Repeatable/Fresh with initial and captured patterns. Current controls survive
   transport restart; Repeatable restores the chosen generator baseline, Fresh keeps
   its evolved generator. Verify trigger-source switches and prepared rate changes.
5. Use Panic, lane mute and plugin bypass during overlapping voices and a pending
   import. Measure the last nonzero output sample: <=50 ms after the safety action.
   Queued clocks must not resume later. Record host callback-suppressing bypass as
   a separate host behavior rather than claiming the plugin processed absent calls.
6. Use four instances with distinct sources, controls and seeds/captures. Change and
   replace only one; verify the other three's sound, media and state remain unchanged.
   Close editors, delete/recreate a track and reopen the Set without orphaned work.
7. Change device/rate/buffer through supported routes, including interruption and
   recovery. Record observed latency/tail and fault feedback. Unsupported settings
   must fail safely and recover on valid preparation. Do not infer unavailable rates.

Store action timestamps, screenshots, owned audio/event traces, route settings and
per-row PASS/FAIL/BLOCKED under `evidence/native/us5-lifecycle/`. Count real observations;
leave unexecuted rows PENDING. Listening, sustained timing and offline parity have
separate records and candidate identities.
