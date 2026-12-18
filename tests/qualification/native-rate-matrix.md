# T093 — single-instance Live timing and SDK matrix

Passed 2026-12-15 for the user-selected
**30 minutes at 48 kHz and 128 frames**. The remaining configurations have
SDK functional coverage only. The earlier bypass
is historical. See the current preflight and procedure.
T089/T090 and qualified timing instrumentation remain prerequisites.

Apply the complete measurement and strict acceptance method in
[native-sustained.md](native-sustained.md) to one instance. The supported
rate and buffer combinations for functional testing are listed below.

| Rate (Hz) | Buffer sizes (frames) |
|---|---|
| 44100 | 64, 128, 512 |
| 48000 | 64, 128, 512 |
| 88200 | 64, 128, 512 |
| 96000 | 64, 128, 512 |
| 176400 | 64, 128, 512 |
| 192000 | 64, 128, 512 |

Create a fresh instance for the native run so its lifetime counters cover only that configuration. Use three enabled lanes, 24 attainable simultaneous voices, varied pitch/direction and
continuous automation. Record actual capable device/driver/connection/clock for each
row; a configured number without a real route is not evidence. Higher-rate hardware
availability must be observed. Unavailable routes are BLOCKED with the concrete reason.
Record the actual duration per configuration. Only measured durations and settings may be claimed.

Per row retain candidate and Set hashes, exact settings, start/end and duration,
callback counts/histogram/maximum/timebase, overhead, missing/invalid/deadline counts,
host load and independent continuity/dropout observations under
`evidence/realtime/rate-matrix/`. Every observed nonzero callback must remain strictly
below one quarter of its exact block duration. Any threshold violation is FAIL;
missing records invalidate acceptance. Headless runs and sanitizer timings never
complete a native row. Native performance outside the reference configuration remains unqualified.

## Automated functional preflight

The external bundle probe evidence
checks all 18 configurations through the installed bundle's SDK interface. Build
with `make build TARGET=bundle_transport_probe`. The optional final rate argument
selects one of the six supported rates; omitting it preserves 48 kHz behavior:

```sh
build/dev/tests/bundle_transport_probe BUNDLE STATE TOTAL_FRAMES STOP_FRAME BLOCK_FRAMES OUTPUT.wav RATE_HZ
```

The output destination must be new. This is an offline functional probe, not
native timing acceptance, hardware capability evidence or proof of 24 active
voices. The December 8 bypass predates the current measurement procedure.
