# Repository Guidelines

## Project Structure & Module Organization

MARBLS is a C++20 VST3 sample instrument targeting Apple Silicon macOS. `src/` separates `control/` (Marbles generation), `dsp/` (rendering), `sample/` (import), `state/` (persistence), `plugin/` (Steinberg adapter), and `ui/` (JUCE editor).

`tests/` contains unit, integration, reference, render, and qualification suites; shared helpers live in `tests/support/`. Fixture recipes live in `tests/fixtures/`; generated media is ignored. `third_party/` contains pinned dependencies, `licenses/` attribution, and `scripts/` verification tools. Read `docs/DEVELOPMENT.md`, `docs/CONSTITUTION.md`, and `specs/001-generative-sample-manipulation/` before changing behavior.

## Build, Test, and Development Commands

Run from the repository root using the toolchain pinned in `docs/DEVELOPMENT.md` and `CMakePresets.json`; do not substitute system defaults.

```sh
make build                       # Configure and build Debug
make plugin PRESET=release        # Build build/release/MARBLS.vst3
make test TEST=lane_mapping       # Build and run matching CTest cases
make test-asan                   # Separate ASan/UBSan build and tests
make test-tsan LABEL=concurrency  # Separate TSan concurrency tests
make check                       # Verify pins, plan, and sinc coefficients
```

Use `make help` for options. Builds do not install the plugin. Native testing uses an isolated Ableton Live Set and the qualification walkthroughs. Avoid concurrent Make invocations sharing a build directory.

## Coding Style & Naming Conventions

Follow adjacent code: four-space C++ indentation, `PascalCase` types/files, `lowerCamelCase` functions/variables, and component namespaces under `marbls`. Retain SPDX headers and `#pragma once` in headers. CMake uses two-space indentation. No project-wide formatter or linter is configured; avoid unrelated reformatting and vendored-source edits.

## Testing Guidelines

CTest runs the custom `tests/support/TestHarness.h` harness. Name C++ suites `FeatureTests.cpp` and register snake_case targets such as `lane_mapping_tests` in `tests/CMakeLists.txt`.

Runtime changes require meaningful red-green-refactor tests; documentation changes require consistency checks. Control seeds, clocks, and fixtures; state audio tolerances. Cover affected boundaries and failure paths; no numeric coverage threshold is configured. Record task evidence under `tests/qualification/evidence/automated/Tnnn/`. Report automated, native-host, listening, and timing results separately; pending checks remain pending.

## External Live Batch-Render Qualification

Use [the batch-render procedure](tests/qualification/native-render-batch.md) for T037 instrument-output evidence. `scripts/native-render-batch.py` provides `prepare`, `inspect`, `verify`, and `reconcile`; `scripts/render_batch_oracle.py` supplies the independent playback model. The `render_batch_state` helper uses the existing state codec and is not linked into the plugin. Keep this tooling outside the plugin and independent of the temporary import runner.

```sh
make build TARGET=render_batch_state
python3 tests/support/NativeRenderBatchTests.py build/dev/tests/render_batch_state
ctest --preset dev --output-on-failure -R '^native_render_batch_tooling$'
```

Codex operates Live's export UI, with the same documented procedure available as a manual fallback. Preserve the active Set and unsaved work. Qualify the generated single-track control before the eight-track mixed pilot, then reopen/re-export without plugin editors before expanding the run. Use Selected Tracks Only, stereo float32 WAV at 48 kHz, and the manifest's exact range/settings; disable normalization, dithering, mono conversion, loop rendering, and return/main effects. Long boundary runs stay separate; 16–32-track batches require their own native loading/memory checks.

Preparation and XML/state inspection do not establish native qualification. Require actual Live observation, loaded candidate identity, a separately saved and inspected native Set, export-settings evidence, and complete independent audio comparisons before promoting rows. Keep decoder accuracy, offline playback, Live-format acceptance, real-time/freeze parity, listening, and timing separate. Never use alignment searches or fitted gain. Missing files, unexpected results, or mismatched hashes stop verification; failed batches promote no rows. `reconcile` writes a new derived matrix without overwriting historical evidence.

Prepared directories contain absolute payload references: keep them in place or regenerate at the new location. Use new preparation/export destinations and fresh observation/result files for retries; preserve failed attempts and immutable plans. Reusing verified PCM after a candidate rebuild qualifies playback only, not that candidate's import path. The temporary import runner must still be removed and the final candidate revalidated before GA under T100.

Keep completed runs outside Git. See [local qualification storage](docs/DEVELOPMENT.md#local-qualification-storage) for archive and audit instructions.

## Commit & Pull Request Guidelines

Use concise imperative subjects, optionally scoped, such as `dsp: Bound voice release`. PRs should explain behavior, reference relevant tasks/issues, list validation and limitations, and include editor screenshots for UI changes.

## Audio & Data Safety

Keep allocation, deallocation, decoding, I/O, blocking synchronization, and UI work outside audio callbacks. Preserve source recordings; use owned fixture storage. Never distribute user-owned recordings or alter sibling Cobbles checkouts without explicit scope.
