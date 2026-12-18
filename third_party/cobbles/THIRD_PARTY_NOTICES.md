# Third-party source and modifications

## Marbles

Author: **Emilie Gillet**. License: MIT, retained in every upstream file.
Original project: <https://github.com/pichenettes/eurorack>.
Source checkout: `f4cfa7697095a28d292bff758beb51deb49b5a86`.
Imported from the user-provided local `eurorack/marbles` tree.

`third_party/marbles` contains the random/ramp engine, resources and scale
recorder. `src/FactoryScales.h` contains the original six factory scales from
`settings.cc`, with its MIT notice. `tests/reference/marbles` retains pristine
engine source for differential tests.

Changes to the production copy:

- Narrow `cobbles::EngineAccess` friend declarations for field-wise snapshots.
- Optional host PPQ input and phase priming in TGenerator; original internal
  and trigger-clock paths remain available.
- Explicit initialization of RampDivider's reset flag and RampExtractor's
  maximum output phase, formerly dependent on firmware static storage.
- Safe lookup at LagProcessor's exact phase-1 endpoint.
- Safe inverse-CDF lookup at inclusive endpoints after symmetry/tail scaling.
- Keep random uniform floats below 1 after integer-to-float rounding; define
  the full-scale external-sample conversion to an unsigned random word.

The adapter initializes all Y scale slots with valid factory/learned scales;
the firmware leaves Y's quantizer masks empty above the unquantized setting.
Hardware UI, calibration, analog circuitry and the Mutable Instruments logo
are not included.

## stmlib

Author: **Emilie Gillet**, MIT notices retained in source.
Original: <https://github.com/pichenettes/stmlib>.
Pinned commit: `e3bd7c9cc00e4364166f9905c0509b6ffd0535ec`, matching the eurorack
checkout's submodule revision. The desktop build uses `TEST=1` to select portable
code. The two hysteresis quantizer classes have EngineAccess friend declarations
for snapshots. Hardware-only third-party subdirectories are not compiled.

## JUCE

JUCE **9.0.6**, commit `654bdbc7a9db0dae90849b44abe91f339e9f0768`.
Original: <https://github.com/juce-framework/JUCE>.
Used under **AGPLv3**, with no JUCE source modifications. The complete source
archive includes JUCE's `LICENSE.md` and its dependency notices. The build
re-signs the final macOS VST3 bundle after JUCE writes `moduleinfo.json`, so that
the signature covers the finished bundle.

Dependency licence files are copied verbatim into `licenses/`, including JUCE's
SPDX inventory. This software is based in part on the work of the Independent
JPEG Group. The complete source package retains all original dependency notices.

Cobbles code is GNU AGPLv3; see `LICENSE`. Trademarks remain their respective
owners' property. The Cobbles name and original interface identify this as an
independent derivative.

