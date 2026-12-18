# Import transaction and ownership

`ImportService` accepts a path on the control side and performs preparation only
when the instance's bound worker calls `work()`. Views own no work. One pending
request replaces earlier pending requests; a monotonic identifier is checked at
chunk boundaries and again under the publication lock. Cancellation acknowledges
immediately, with descriptor and staged-asset cleanup left to the worker.

The worker rejects a descriptor's logical size above 2 GiB before hashing or
decoding, holds it read-only, and reads at most 64 KiB per system call. It checks
file identity, length, mtime and ctime against both the held descriptor and current
pathname, and compares complete-file SHA-256 before and after preparation. No
source file is written. Probe, hash, decode, identity, waveform, verification and
publication all share the original request deadline, including pending and
retirement waits. A timeout preserves the previous patch and cannot count as a
performance pass. Controlled-clock tests verify accounting, not throughput.

Preparation reserves 512 MiB playable storage, 128 MiB scratch and 16 MiB waveform
plus the asset object before any decoder starts. The normal instance reservation
also includes the existing service/runtime accounting. The typed planar PCM is
allocated once and moved into the immutable asset; analysis makes no full PCM
copy. The waveform stores 256-source-frame extrema followed by pairwise levels,
with checked sizing before allocation. At most two asset generations can exist;
a retired generation's portable-save lease delays reclamation and another import.

Scratch reserves 2 MiB for fixed source/probe/hash/packet buffers and bounded
PCM reader structures. The remaining 126 MiB is the hard tracked heap ceiling
for libFLAC/libogg/libvorbis, including allocation headers and simultaneous old
and new realloc storage. The ledger is worker-local. A failing allocation unwinds
the pinned C objects compiled with `-fexceptions`; partial library state is not
traversed during failure cleanup. The ledger releases it after unwinding. Vendor
files are unchanged: a forced build header supplies allocation hooks. This is a
pinned-toolchain implementation, not a portable C exception contract.

Tests inject failure at all 580 Vorbis and 16 FLAC allocation positions for the
selected fixtures, verify zero outstanding tracked allocations, recover on the
next decode, and run simultaneous successful/failing workers. The codec matrix
also runs with the allocator enabled. Scratch reservations below the fixed-buffer
allowance fail before probing. AudioToolbox/AVFoundation internal storage and
host/OS allocator overhead are opaque to these hooks; integrated attribution and
process memory measurements remain required by T094. These component tests do
not establish the native 768 MiB/1.5 GiB process-memory qualification.

Successful publication goes through `StateCoordinator::replaceSample`: it uses
the current revisioned patch, replaces sample/reference/provenance, rebuilds the
full region and min(16, frames) slices, clears sample-bound capture, and publishes
one asset command. Decode/cancel/stale-request failures cannot partially update
those values. The future audio adapter must consume that command, fade old
voices and acknowledge retirement; T031 does not claim audible swaps or a running
processor-owned thread. T034/T086 connect those lifecycle boundaries.

Evidence: T023 transaction reds
and T031 implementation.
