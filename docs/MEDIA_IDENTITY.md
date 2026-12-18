# Playable identity and original-source provenance

`MediaIdentity` operates on worker-owned source bytes and typed decoded PCM.
Integer planes retain left-aligned int32 values and normalize exactly by 2^31.
Float planes preserve finite values outside [-1,1]; non-finite values become zero
with an accumulated warning count, and negative zero becomes positive zero.
Sanitization is idempotent. Cancellation can interrupt analysis and hashing; a
cancelled staging buffer may be partially sanitized and must not be published.

The `audioIdentityV1` SHA-256 input is exactly:

| Field | Bytes |
|-------|-------|
| Domain marker | 17 ASCII bytes `MMUCS_AUDIO_ID_V1`, no terminator |
| Identity schema | little-endian uint32, value 1 |
| Source sample rate | little-endian uint32 |
| Playable channels | little-endian uint32, 1 or 2 |
| Playable frame count | little-endian uint64 |
| Layout | uint8: 1 mono, 2 ordered L/R |
| Samples | finite float64 bit patterns in little-endian order, frame then channel |

The source storage tag and file path are absent. Exactly equal playable values
in int32 and float32 storage therefore match. A lost integer low bit, swapped
channel, rate or frame count changes the identity. Comparison has zero tolerance;
decoder qualification tolerances do not relax relink identity.

The pinned system CommonCrypto SHA-256 implementation uses a stack context. Audio
packing and file reads use fixed 64 KiB buffers, with no extra full PCM allocation.
File SHA-256 covers the complete validated logical extent, independent of playable
identity. Source-stability and request/publication ownership remain ImportService
responsibilities; this helper cannot prove a descriptor did not change on its own.

`describeSource` validates decoded shape and valid-frame bounds before assembling
original-file hash/length, container/codec, decoder/platform identity, source and
selected channels, depth, raw/valid/priming/remainder counts and sanitization count.
The current referenced-file hash is a separate MediaReference field. A relink or
collection can change that reference without replacing the original provenance.
The later service transaction wires these values to immutable SampleAsset creation.

T022/T030 retain intended red, independently computed canonical/SHA-256 vectors,
integer precision, cross-representation/ordering, sanitization, bounded read and
allocation checks, provenance bounds and analysis-cancellation regression evidence.
These unit results are separate from actual format decoding, resource timing,
source-stability transactions and native relink qualification.

## Factory demos and User presets

A saved factory demo has a distinct `FactoryDemo` reference with a versioned
identifier such as `/MARBLS/v1/Drums.wav`. Only that reference kind resolves
against the four embedded WAVs. A disk file with identical bytes stays an
external source. Restore verifies the referenced size, file digest and playable
identity. A missing or changed recording keeps its recovery state when browsing.

Settings files carry a fallback demo index. They apply to an existing recording
without changing its reference or provenance. Complete presets embed the
playable PCM and become portable references, even when saved from a demo.
Collection moves the reference to the project copy. Both kinds of referenced
recordings stay selected when browsing the bank. See the [preset guide](../README.md#save-a-user-preset).
