# Exploration editor

The direct VST3 controller exposes exactly 55 stable parameters. The refreshed
editor opens on Explore, with Rhythm, Variation and Memory panels and a selected
lane. Coral, turquoise and amethyst consistently identify lanes 1, 2 and 3. Lane 2
is initially selected; selecting a lane does not change its enable state or patch.

Explore contains Rate, Rhythm Bias, Jitter, Spread, Steps, Deja Vu, Rhythm Model,
Loop Length and both independent memory modes. The memory hint identifies when
Deja Vu is bypassed or both groups are Off/Locked. Each lane retains enable,
position, transpose, length, direction and their four individual X amounts, plus
level and pan. The selected lane's controls appear beneath the three summaries.
Details contains Clock Range, X Bias, X Range, Diversity, Scale, X Clock, Trigger
Source, Restart Mode, Fade In, Fade Out and Bypass. Output stays in the header.

Numeric controls retain physical ranges, fractional transpose and double-click
defaults. Vertical dragging adjusts rotary controls; Shift reduces drag sensitivity
to one tenth. Text entry uses displayed units: a 37.5% amount enters physical 0.375;
pan uses signed percentages and transpose uses semitones. These displays do not
reinterpret generator settings as linear event probabilities. Discrete menus retain
their original order and Loop Length's nonuniform values. Wheel scrolling moves
the viewport without accidentally adjusting numeric controls. Tooltips and the
focus/hover help line explain musical relationships.

The default size is 1000 x 760; the existing 640 x 400 through 1600 x 1000 host
constraints are unchanged. Explore and Details fit at 900 x 760 and above without a
scrollbar. Only surplus height expands the waveform and control panels.
Smaller windows reflow and scroll when needed. Navigation,
import/media/cancellation, pattern actions, Output, Panic and recovery confirmation
remain outside the scrolling area. Keyboard focus scrolls parameter controls into
view. Changing lanes preserves the scroll position; changing screens returns to
the top. Navigation commits text entry and closes outstanding gestures before
hiding controls. Every parameter has one authoritative widget.
Taller wide windows give the waveform and dials additional vertical space.

`InstrumentStyle` draws the jewel-tone panels, custom dials and original geometry
using JUCE primitives. `ParameterControl` owns value presentation and fine dragging.
`GeometryView` caches interlocking-circle paths on resize and smoothly illuminates
them using the existing bounded lane voice telemetry. It neither intercepts input
nor participates in accessibility navigation. Animate artwork disables this
illumination immediately, leaving the same static drawing. Screen, lane and artwork
preferences are local to the view; no plugin IDs, parameters, state schema, audio
processing or telemetry structures changed, and no assets or dependencies were added.

The controller provides begin/perform/end edit gestures to the host. Each accepted
perform first enters the revisioned coordinator, then updates the controller and
notifies the host. Invalid values, gestures without a begin, duplicate begins and
busy reservations do not produce perform notifications or change the patch.
Text-entry/menu edits use a complete gesture; dragging keeps one gesture open.
Closing the editor ends its outstanding gestures. Views retain the controller for
callback lifetime; the processor still owns service shutdown.

The processor publishes a bounded copy of parameter values and completed revision
with its existing telemetry. The editor polls at 30 Hz. Controller refresh waits
for an accepted UI revision to complete and does not overwrite an active gesture.
Host-origin changes update widgets without generating new UI gestures. No JUCE
widget or controller call runs on audio.

Green handles above the waveform move the region's start/end. Interior slice lines
move without crossing adjacent boundaries. A drag previews locally and commits
one revisioned action on release, avoiding a burst of target-slot reservations.
Changing the requested slice count rebuilds equal slices; short regions may show
fewer effective slices while retaining the requested count. Coordinates are source
frames and the region is half-open. Playing voices keep their original extents.

Click a slice or choose it in the Slice menu, then use Audition; double-clicking a
slice also requests audition. Audition is available with transport stopped and no
MIDI voices; it uses lane 2's forward base settings without advancing the generator.
Region/slice actions, audition, Import/Cancel and Panic stay outside the automation
list. Each lane displays active voice count, including releases, and the shared
dropped-event counter remains visible. Capture/recovery and host behavior retain
their own implementation and qualification records; the refresh adds no new audio
capabilities or host qualification claims.

T042 contains the compiled intended-red tests. T046 records the controller/editor
matrix, real Cocoa attach/reopen and bounded concurrent audio/editor regression.
The privately owned Reflections excerpt is used only in ignored local screenshot
artifacts under build/ui; no recording or waveform image is included for publication.
These are offscreen and SDK harness checks, not an observed Live workflow or
human-listening result.

The 2026-12-01 refresh adds a separate T046 supplemental record
without replacing the historical evidence. Its screenshots use an original,
procedurally generated four-second stereo study in ignored `build/ui` storage.
Run the exploration suite with `MARBLS_EXPLORATION_PREVIEW` set to an absolute output
prefix to capture both screens, all selected lanes, complete scrolling canvases,
the empty state and a 2x image. `MARBLS_EDITOR_SOURCE` optionally selects a locally
owned recording; without it the suite uses its owned generated fixture.
