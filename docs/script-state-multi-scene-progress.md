# Multi-scene Script State progress core

HCP2 is a renderer-independent, single-file checkpoint for an explicitly
admitted set of scene-local typed Script State snapshots. It extends the
existing [HCP1 restart checkpoint](script-state-restart-checkpoint.md) and
shares the existing HKS1 record encoder, decoder and store. It neither adds
a campaign flags database nor grants scripts access to other scenes' State.

## Ownership and identity

The caller chooses the same stable project ID and per-user slot policy as
HCP1. Each entry is the exact canonical project-relative scene path and an
independently owned typed State store. The active scene must be one of those
entries. Scene-local document object ID, behavior ID and numeric key may be
identical in two scenes; they remain independent. Paths must use canonical
slash spelling and confined segments. Exact duplicates, unsorted identities
and Windows case aliases are rejected. The host must verify all scene paths
against its authoritative catalog and physical file identity (including
hard-link or junction aliases); the storage core has no authored-root
filesystem authority.

`henka_script_progress_create` requires an explicit caller-admitted scene
limit, normally the verified project/catalog scene count. It allocates only
the collection header initially. Each admitted, verified entry owns the
ordinary bounded State store; allocation grows by actual entries, not by
untrusted declared file count. There is no whole-file HCP1 64 KiB ceiling
for HCP2; individual HKS1 payloads retain their existing bound. The caller
must admit sufficient memory for both a current and a validation candidate
collection, plus per-record I/O workspace. Existing HKS1 limits and behavior
are unchanged.

The collection exposes borrowed canonical paths for catalog validation and
independent clones of scene stores, never mutable borrowed store pointers.
Put prepares a complete owned clone before publishing. When a future host
prepares scene retirement, it may pre-stage a snapshot and then
`henka_script_progress_replace_existing_scene` copies final validated State
into the existing exact scene entry without allocation. No other scene key
is inferred or created. Active scene's live runtime store remains authoritative
until it is explicitly transferred to the collection; inactive entries are
snapshots, not an independent live campaign store.

## Format and transaction

The 32-byte little-endian HCP2 header contains:

- magic HCP2 (0x32504348), version 2;
- project-ID length (u32), active canonical scene-path length (u32);
- scene count (u32), body byte length (u64), CRC-32 of the body (u32).

Body layout: project-ID bytes; active scene-path bytes; then each scene in
ascending exact canonical path-byte order. Each record is a u32 path length,
u32 HKS1 payload length, path bytes and HKS1 bytes. Within each HCP2 payload,
records are canonically ordered by stable object ID, behavior ID, numeric
State key. This is the same HKS1 format and shared codec; HCP1/editor
serialization order and bytes are unchanged. Equivalent HCP2 snapshots
produce the same bytes regardless of scene or typed record insertion order.

Header arithmetic, version, project identity, body bounds, record counts,
UTF-8 Windows path identity, confined canonical path segments, active-scene
membership, record identity/order, exact EOF and CRC are verified before
publishing the candidate. CRC detects accidental corruption; it is not
authentication, encryption, anti-cheat or malicious-writer containment.

Each HKS1 payload is encoded/decoded independently through a bounded buffer.
The complete HCP2 file is never materialized as one memory allocation.
The existing confined slot path and reserved-temp/flush/atomic publication
authority are reused. Missing load succeeds with present=false and leaves
the receiver unchanged. Failed load leaves the complete receiver intact;
failed save retains exact prior file bytes. A save over valid HCP2 may not
silently remove any previously persisted scene. First create is no-clobber;
one cooperating process must own the slot, as with HCP1.

## Explicit HCP1 migration

HCP1 remains readable and writable through its unchanged single-scene APIs;
those APIs refuse HCP2. HCP2 load/save normally reject HCP1. Only the new API's
non-NULL explicit legacy scene argument permits conversion from the same
project and exact HCP1 scene. Loading prepares a one-scene in-memory HCP2
candidate and does not change disk. A later deliberate HCP2 save can replace
that HCP1 only if it retains the original scene. The caller must verify that
the legacy scene actually matches the project's prior startup identity.
There is no inferred cross-scene reinterpretation or migration on ordinary
legacy launch.

## Separate standalone transition host

The separate [standalone scene route host](project-scene-routes.md) uses this core.
An authored route must name an exact source scene, eligible interaction
target, committed typed State condition, destination scene and authored
destination controller/spawn. The host should prepare a complete isolated
destination scene/session and its own State, input/camera/dialogue/audio
resources before retiring the source. Any candidate-load/start failure
leaves the source live. Existing Stop/Destroy callbacks can fail after the
source VM and runtime are retired; exact VM rollback is not available.
Such a retirement failure must explicitly terminate without publishing a
successful transition or writing disk. It must never be described as a
restored old VM.

The host can pre-stage the source snapshot before retirement, replace it
allocation-free with final State only after successful Stop, and switch the
active canonical scene. Only the player's explicit Save & Exit policy
should atomically publish the resulting multi-scene checkpoint. Returning
to a prior scene restores only its own State. The host validates scene-specific player/dialogue bindings and authored
spawn, and can save/restore the active scene. Shared cross-scene script condition access remains separate work. The optional
[project-scoped typed State foundation](project-scoped-progress.md) is a
separate explicit domain in the same atomic slot; scene-local IDs remain isolated.


### Bound weather checkpoint metadata

A scene using an authored HWTK binding retains the exact successful Play cursor
when an explicit restart checkpoint or routed progress save commits. The
optional scene-local HKS1 version 4 suffix records the canonical relative HWTK
path, uppercase SHA256 of its canonical encoded bytes, authored initial tick,
current tick, track rate and the fixed simulation-rate denominator/remainder.
These are native host metadata, not script keys or project-global grants.
Unbound scene payloads retain their existing HKS1 representation; HCP1/HCP2/HCP3
envelopes retain the original atomic owner and legacy readers reject an unknown
nested payload version. A changed asset or binding is not silently interpreted
as equivalent, even if the initial sample still matches. Restore stages State
and validates the exact dependency before publishing the candidate. The editing
scene and authored HSCN stay at their initial sample. This does not imply
persistence of any unbound weather simulation or production graphics acceptance.
