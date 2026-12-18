# State wire format, schema 1

This is the bounded host-state value archive implemented by
[StateCodec.cpp](../src/state/StateCodec.cpp). It does not resolve media or install
a patch in the host. Those transactions remain separate implementation tasks.

The 20-byte header contains eight ASCII bytes `MMUCSTA1`, a little-endian u32
schema (1), a little-endian u32 payload length (at most 1,048,576), and a
little-endian CRC-32/ISO-HDLC of the payload. CRC uses polynomial `0xedb88320`,
initial state `0xffffffff` and final complement; `123456789` yields `0xcbf43926`.
It detects corruption and is not an authentication mechanism. There must be
exactly one complete payload with no trailing bytes.

Payload traversal order is explicit in the codec: patch schema/algorithm/factory
identity, sample-presence flag and identity, original-source provenance, current
media reference, region/slices, parameter values, working state, capture and
accepted/completed revisions. The current referenced-file hash remains distinct
from the original-source hash and canonical playable-audio identity.

- Integers retain their declared fixed widths, little endian. Enum tags and
  booleans use one byte; booleans permit only 0/1. No C++ layout or padding is saved.
- IEEE float32/float64 values are serialized as their bits. Non-finite values fail.
- Text has a u32 byte length followed by UTF-8, bounded by the declared fixed
  capacity. Embedded NUL, truncated/overlong sequences, surrogate code points and
  values above U+10FFFF fail. No pointer or allocator metadata is serialized.
- Parameters contain a u32 count of 55 and numeric-ID/float64-value pairs. Readers
  require every known ID exactly once, independent of entry order. Unknown IDs,
  duplicate IDs and invalid physical values fail.
- Slice geometry contains requested/effective counts, revision and exactly
  effectiveCount+1 u64 boundaries. Count and geometry validation precede use.
- Generator archives contain a u32 version, u32 byte length and bounded bytes.
  The inherited field order uses eight-byte little-endian scalar slots, including
  exact f32 bits with a zero upper half. Capacity is 32,768 bytes. No entropy
  buffer writes are introduced; all archived pointer-like offsets are rebased
  and validated by the core's field visitor.
- Working state retains current and initial engine archives, bridge counters,
  partial inputs, delayed control frames, automation endpoints, seed/action state
  and completed revision. Optional capture retains its complete patch values and
  restart archive. These are control continuations, not recorded audio or voices.
- Accepted intents follow the revisions: a u32 count (0–32), then 26 bytes per
  entry: u64 revision, u8 kind, u32 parameter ID, f64 physical value, u32 seed and
  u8 folded flag. Revisions cover the uncompleted accepted range exactly. Scalar
  and complete-target values are already folded into the saved mirror; their
  entries acknowledge pending handoff. Capture remains an uncompleted boundary
  intent beside the old capture. Runtime slot handles are never serialized.

Encoding validates the whole value graph and engine archives and measures the
bounded payload before writing the destination. Decoding checks envelope and
checksum, parses into owned staging values, validates UTF-8/geometry/controls/
references/core archives and only then replaces the destination. Failed engine
restore also stages and preserves the active generator. Raw parsing and core
restore validation are non-processing operations; processing must receive owned,
prevalidated state through the coordinator.

The current shape model and wire format contain no source audio, decoder jobs,
temporary files, voices or queued external MIDI. The coordinator folds accepted
values and preserves pending intents without waiting for an audio callback; see
[state coordination](STATE_COORDINATION.md). Media resolution/recovery is US4
work. The unit tests do not establish native host save/reopen, complete musical
Capture/Reset behavior or portable-preset acceptance.
