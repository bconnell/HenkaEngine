# Explicit runtime restart checkpoint

The typed Script State store remains the sole authoritative runtime behavior
state. Its original HKS1 sidecar APIs and editor stopped-only Save/Load
semantics are unchanged. The new renderer-free checkpoint functions allow a
runtime host to persist one scene's State after an explicit decision and
prepare State before a later runtime start.

## Ownership and identity

- A caller supplies its own trusted per-user data root, a stable lowercase
  ASCII project identity (1–64 letters, digits, hyphens or underscores), a
  normal save slot name, and the project's canonical relative scene path
  (1–511 bytes, slash-separated). Obtain the actual canonical spelling from
  the project catalog, not a guessed filename, user-editable label or runtime
  entity handle. Renaming a scene requires an explicit migration policy.
- The existing save-slot authority resolves `saves/<slot>.save` beneath that
  root. The runtime host must own the root and select a slot distinct from
  other product/preview slots. Existing regular files with a different
  identity, format, or malformed content are never overwritten.
- Path preflight rejects symlinks/reparse points and nonregular descendants.
  Single-writer, caller-owned root semantics apply; the preflight is not a
  sandbox against concurrent path substitution. First publication uses
  atomic no-clobber publication; later saves replace only after verifying the
  existing checkpoint's identity and payload. Concurrent writers are not
  supported; a future host must enforce exclusive ownership.
- No authored project data or editor baseline is written by these APIs.
  A missing slot returns success and `present=false` without replacing the
  receiver's current store. Errors return `present=false`, leave receiver
  state unchanged and never imply a new-game decision.

## Format and transaction

HCP1 is a single bounded little-endian file. Its 24-byte header contains
magic HCP1, format version 1, project-ID length, scene-path length, HKS1
payload length and CRC-32 of the remaining body. The body is the exact
project-ID bytes, exact canonical scene-path bytes and ordinary HKS1 payload.
The HKS1 serializer/parser is shared with the editor: same typed values,
persistent object/behavior IDs, capacity and rejection rules. The outer file
is bounded by the existing 64 KiB maximum. Length, identity, CRC, version,
record structure and uniqueness are checked before candidate publication.
CRC detects accidental corruption; it is not authentication, encryption,
anti-cheating or protection against a malicious writer with access.

Save writes a unique, exclusively reserved sibling, flushes and closes before
atomic publication. Failure leaves the previous slot bytes; only the writer's
owned temporary file is removed. The new-slot path can fail closed on
filesystems that do not support existing hard-link publication.

## Not implemented by this core

There is no automatic host save, restart menu, authored-project manifest
identity, campaign-wide script API, transition request or automatic scene
loading in these functions. The separate [standalone player integration](project-player-progress.md)
uses explicit opt-in, loads before OnStart, and saves on intentional Escape
after successful Stop. Render-only check mode remains write-free.

Document object and behavior IDs are only scene-local. Two scenes may have
identical pairs and different State; a checkpoint can never reinterpret one
as the other. The independent [HCP2 multi-scene checkpoint core](script-state-multi-scene-progress.md)
retains isolated scene snapshots; its future standalone transition host must explicitly define
scene identity and validated shared campaign consequences or transition
conditions, while preserving the authoritative typed store. It must not
silently merge IDs, add a second mutable campaign flag database or write
checkout State into the authored project.
