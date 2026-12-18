# State coordination and slot ownership

`StateCoordinator` serializes edit, target acceptance, snapshot consumption and
save calls with an off-audio mutex. It owns an independent desired-state mirror,
one compact 32-entry command/intent journal, a fixed encoding buffer, three audio
snapshot slots and two complete-target slots. It never reads a live mutable core.

Each slot has a single atomic generation/ownership word. Ownership progresses
Free → Writing → Published → Reading → Free. The writer attempts each fixed slot
once and cannot overwrite a held reader. A reader must release the exact slot
and epoch; stale handles cannot release or acquire reused storage. Audio target
acquisition and completion publication use these bounded operations without
allocation, deallocation, mutexes or waits. The caller owns processing quiescence
before destroying the coordinator.

Accepted parameter values update the mirror immediately. Complete Install/Reset/
New Pattern targets are validated off audio and copied to immutable target slots
before their compact command is published. The target's full values are folded
into the mirror; the journal holds no additional full patch copies. Target and
save-byte reservation failure returns Busy without accepting a revision or
changing the mirror. Incoming target revisions are rebased to the instance's
command order. This foundational API accepts complete targets with no pending
intents; restored pending intent streams are supported by construction. Active
host/media restore integration remains later work.

One 32-entry pool retains commands through consumption until a coherent completed
snapshot acknowledges them. The coordinator stages replay of newer scalar intents
onto an owned snapshot copy, rejects snapshots older than the latest accepted
complete target, and ignores older publication epochs even at the same command
revision. Acknowledgement and serialized-byte rebasing commit together. A stale
snapshot cannot undo accepted state or prematurely retire its commands.

Reservations include the encoded mirror and conservative per-intent headroom
under the 1 MiB payload cap. Scalar/complete-target entries reserve 64 bytes each;
Capture reserves 64 KiB for potential capture archive/geometry/control growth
plus its compact intent. The fixed target slots provide a separate bound on full
patch handoffs. If any reservation cannot succeed, the previous accepted state
remains usable. Reduced-capacity test fixtures exercise the same accounting with
less headroom; the separate journal tests cover the exact 1 MiB boundary.

Save reads the mirror plus unacknowledged intents without waiting for processing.
Pending Capture preserves the old captured baseline and latest completed working
state. It does not fabricate a future capture. On construction from saved state,
already-folded commands are explicitly marked for acknowledgement without redoing
their state changes; Capture remains an action for the consumer. The instrument's
musical capture/reset/reseed workflow and stopped-boundary execution are US3 work.

The audio caller takes an `AudioCommand`, copies/applies its prevalidated target
or scalar values, then releases the target lease. It publishes a coherent value
snapshot at a complete native boundary. Full snapshot slots cause a failed
publication, never an audio retry. Future host adapters must also account for
these bounded copies in callback timing and handle invariant failures safely.
The foundation tests use an explicit value-command actor, not a playable plugin.
