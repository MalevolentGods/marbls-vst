# Source provenance

The selected project route is **AGPL-3.0-only**, including the Cobbles derivative
and JUCE's AGPL option. See [LICENSE](../LICENSE), the verbatim license inventory
under [licenses](../licenses/THIRD_PARTY_NOTICES.md), and
[source-manifest.json](source-manifest.json) for every vendored file's SHA-256,
size, executable bit, component revision and source location.

T001 provisions build inputs; T005/T006 characterize and adapt the generator.
The playable source build and automated implementation evidence are tracked in the
validation ledger.
Native support, listening and distribution claims require their own candidate-specific
qualification; source provenance alone does not establish them.

## Production and pristine references

`third_party/cobbles` is an exact subset of Cobbles commit
`fb418dbf1287099b7903ebc735a0676bbfc06a17`, exported from Git objects rather than
the sibling working tree. It includes the engine, field archive, factory scales,
reference tests, Marbles/stmlib sources and bridge source. Its `Sequencer` remains
reference-only; the instrument must not inherit its MIDI-output behavior.
The sibling checkout is never a build-time dependency and was not modified.

`third_party/reference/marbles` contains the 25 upstream files identified by
Cobbles' manifest, checked against eurorack commit
`f4cfa7697095a28d292bff758beb51deb49b5a86`. Both production and upstream hashes
were checked before provisioning. `third_party/reference/stmlib` is the pristine
`e3bd7c9cc00e4364166f9905c0509b6ffd0535ec` source tree. Production stmlib differs
only in `dsp/hysteresis_quantizer.h` (EngineAccess friend declarations).

Inherited production changes are documented verbatim in
[Cobbles' notices](../third_party/cobbles/THIRD_PARTY_NOTICES.md): snapshot access,
host PPQ/phase handling, initialization and bounded lookup/random endpoint fixes.
They are part of the production reference. They must not be silently attributed
to pristine Marbles or described as exact hardware emulation.

There are **no local edits to any vendored input**. T006 copied `MarblesEngine.h`,
`MarblesEngine.cpp`, `EngineState.h` and `FactoryScales.h` into `src/control/` and
changed the owning namespace from `cobbles` to `mmucs::control` at that gate.
The product rename changed that namespace to `marbls::control`.
Copyright and license notices remain intact. The candidate separately compiles
the pinned production Marbles/stmlib sources under private namespace tokens;
the `cobbles` token maps their existing snapshot friend declarations to the new
owner. No generator algorithm changes, new entropy writes, global RNG or host/UI
dependencies are introduced. T011 reproduced the inherited mutation-on-failed-
restore behavior and acceptance of noncanonical float-slot bits. T012 changes
only archive validation/application: a stable owned snapshot is validated on a
staging engine before active mutation, and f32 slots require a zero upper half.
T018 adds fixed native scalar capture/application through the same field visitor,
with destination-local pointer rebasing and no host byte parsing during processing.
It also adapts the basic Host timing from Sequencer into ClockBridge, retaining
five-frame cadence, two-frame alignment and delayed raw-t results while replacing
double counter comparisons with exact integer arithmetic. The unchanged scheduler
remains a test oracle. See [bridge contracts](CLOCK_BRIDGE.md).
Valid generator processing and archive continuation remain unchanged.
The current [adaptation inventory](control-adaptation.json) and
[source diff](control-adaptation.patch) record these changes against the pins.
The [state wire format](STATE_FORMAT.md) specifies the independent patch codec;
raw parsing and validation are non-processing operations.

The reference evidence
records pairwise coverage, precise upstream limitations, intended candidate
failure and bit-exact green comparisons. The separately named endpoint attribution
target is a test diagnostic, never a production dependency or a pristine oracle.

## Framework and codecs

JUCE 9.0.6 is exported at `654bdbc7a9db0dae90849b44abe91f339e9f0768`.
Its SPDX inventory identifies libFLAC 1.5.0, libogg 1.3.6 and libvorbis 1.3.7.
All source notices are retained. Its bundled VST3 wrapper, Opus and networking
are excluded from the planned runtime targets. Keeping unused upstream sources
in the inventory does not make them runtime dependencies.

The direct VST3 SDK is 3.8.0 build 66 at
`9fad9770f2ae8542ab1a548a68c1ad1ac690abe0`, with separately pinned base, cmake,
pluginterfaces and public.sdk trees. Archive SHA-256 and immutable source URLs
are recorded in the manifest. SDK doc/tutorial/vstgui submodules are intentionally
omitted; VSTGUI is not used. Every included SDK license is retained in place.
No JUCE VST3 wrapper is selected.

`scripts/provision-inputs.py` can reproduce these trees from the specified Git
objects and source archives. It refuses an existing file with different bytes;
it does not refresh a pin or overwrite a local edit. The vendored trees suffice
for offline builds without the original sibling checkout.

FFmpeg 9.1 serves as an independent development-time fixture oracle. The
[fixture toolchain record](../tests/fixtures/toolchain.json) documents its signature,
source and binary identities, and decoder configuration. Fixture recipes and
rights are recorded in the [fixture documentation](../tests/fixtures/README.md).

Local source staging is described in the [developer guide](DEVELOPMENT.md#local-source-staging). No source archive or binary has been published.

## Original factory recordings

The chord, bell pluck, formant voice and drum break come entirely from the
oscillators, envelopes and seeded noise in `scripts/generate-preset-demos.py`.
No recorded voice, third-party sample or local listening file contributes audio.
The bank uses the same embedded bytes for playback, portable preset saving and
project collection. See `scripts/preset-demos.json` for the source WAV hashes.

## Qualification media and diagnostic candidates

The listening material manifest (local only) records
the user-authorized drum, vocal and field copies and their hashes. Authorization is
for local qualification only; neither those recordings nor Reflections material may
be included in a distributable source/binary archive. Generated-media ignore rules
are not a substitute for T099's archive inventory and rights review.

The December 11 candidate
excludes the temporary in-plugin qualification commands and capture code.
External harnesses and historical diagnostic evidence remain developer materials.
The T037 evidence
ties the completed native import comparison to that executable and the fixture
manifest.

The December 15 listening build
has a distinct executable hash. Its input list
includes the processor change after the December 14 render checks. Keep the
import, render and listening receipts tied to their original builds.

The staged inventory covers build sources, licenses, fixture recipes and test code.
Review upstream example assets and notices before any distribution. Performance evidence limitations are recorded in the
[developer guide](DEVELOPMENT.md#qualification-dispositions-and-candidate-cleanup).
