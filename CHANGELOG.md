## Unreleased

### macOS playtest 9054260f

- Recover matching collected samples automatically when opening a moved Live Set, including a cold launch. Nested Sets may still need manual folder selection.
- Reduce playback CPU work and keep decoded audio resident during sustained playback. Both 30-minute deadline tests passed at 48 kHz and 128 frames.
- A sample change during playback caused a 16 ms gap in one four-instance test. Listening and wider qualification remain open.

See the [playtest guide](docs/MAC-PLAYTEST.md) and [Mac retest report](docs/MAC-RECOVERY-TIMING.md). The plug-in still reports 0.1.0.

## 0.1.0 (2026-12-18)

### Feat

- audio validation checkpoint

### Fix

- add make install target
