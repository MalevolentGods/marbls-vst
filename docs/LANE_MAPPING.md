# Full event mapping

`mapEvent` is a pure, bounded function. Each enabled lane reads its corresponding
X exactly once: X1 for lane 1, X2 for lane 2, X3 for lane 3. It has no generator,
RNG or Y input. Invalid geometry, controls, lane/generation, corresponding X or
velocity reject without touching the patch. Values of unrelated X outputs are
not read or validated.

Normalize that voltage using the selected 0–2 V, 0–5 V or -5–5 V range and clamp
to `u` in [0,1]. The four choices use the contract equations unchanged:

- Position: clamp `position + positionAmount * (u-.5)`, multiply by the effective
  slice count, floor, then cap at the final slice.
- Pitch: clamp `transpose + 12 * voltage * pitchAmount` to ±24 semitones, retaining
  fractional values. Zero pitch amount directly retains transpose.
- Length: clamp `length * (1-lengthAmount*u)` to [.01,1], floor the resulting
  source-frame extent and retain at least one frame.
- Reverse: flip the base direction only when `reverseAmount > 0` and
  `u >= 1-reverseAmount`.

Forward selects the start of the chosen slice; reverse selects its end. Both
store the same extent length. The event copies source generation, slice, raw X,
normalized u, extent, pitch, direction, velocity, level/pan and global fades.
Changes to geometry or controls cannot mutate this value afterward.

The legacy `mapDefaultEvent` entry forwards to this implementation. Default
parameters still enable only lane 2 and retain the original default slice choices.
T044 preserves exact generator/reference parity and existing default SDK output.
Voice gain/pan ramps, lane mute releases, audition and the full editor bindings
remain T041/T042/T045/T046; this mapping gate does not claim those behaviors.

T040's 24 intended failing sections are followed by 25 passing behavior/control
sections, including every lane/range at zero/full amounts, explicit endpoints,
intermediate fractional values, reverse thresholds, one-frame extents, unrelated-X
isolation, immutable patch state and guarded repeated-call equality. Five affected
executables pass in Debug, Release, ASan+UBSan and separate TSan. This is functional
evidence, not native listening or callback-deadline qualification.
