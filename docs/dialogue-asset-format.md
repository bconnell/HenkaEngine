# Native authored dialogue asset (HDLG v1)

`henka/dialogue_asset.h` adds a native, headless authored graph persistence
boundary to the [dialogue runtime](dialogue-runtime.md). It is a project asset,
not a saved runtime cursor, script state store, game campaign file, or editor UI
model. The caller may load an owned asset and borrow its immutable graph, then
construct independent native dialogue instances for playback. A caller-owned
editable graph descriptor can be validated and saved directly.

Save uses the existing confined regular-file path resolver and shared atomic
stream writer (new file or atomic replacement, old bytes retained on failure).
Load rejects unsafe relative paths, directory/reparse/symlink descendants,
invalid or truncated records, embedded NUL, unsupported versions and trailing
data. The caller must own the project root; the shared confinement mechanism
is a preflight rather than a sandbox against concurrent path substitution.

A single graph validator remains authoritative: both load and save invoke
native dialogue creation to validate UTF-8, stable nonzero IDs, choice IDs,
targets, graph reachability and terminal paths. A temporary validation cursor
is never started or persisted. Runtime dialogue state, revisions, campaign
consequences, audio and UI state are not asset fields.

## Format

Bytes are independent of host endianness, struct padding, compiler and locale.
Every integer is an unsigned 64-bit little-endian value. Each string is a
64-bit byte count followed by exactly that many UTF-8 bytes, without a NUL
terminator. The existing dialogue text validator defines valid scalar
sequences and allowed control characters. Empty speaker means narration;
text and choice label must be nonempty. Authoring order and exact text bytes,
including whitespace and multiple lines, are retained.

```text
magic: ASCII HDLG (4 bytes)
version: u64 = 1
graph ID: u64
entry-node ID: u64
node count: u64
repeat node count:
  node ID: u64
  speaker: byte-count + bytes
  text: byte-count + bytes
  choice count: u64
  repeat choice count:
    choice ID: u64
    destination node ID: u64 (0 = explicit end)
    label: byte-count + bytes
EOF (no trailing bytes permitted)
```

This follows the existing versioned streaming asset/persistence pattern rather
than a competing settings parser. Dialogue text may be multiline and exceed
the ordinary settings value size; duplicate settings keys are not a suitable
strict authored-graph identity mechanism.

Declared counts and sizes must fit platform allocation arithmetic; the reader
does not allocate from those declarations alone. Storage grows as complete
records and actual string bytes are received, with checked geometric growth
and complete candidate cleanup. No fixed node, choice or text ceiling is
introduced. Available memory and actual source size determine admission.
A loaded graph is published only after full stream validation and close.

## Validation

`henka_dialogue_asset_tests` verifies deterministic Save/Open/resave,
stable 64-bit IDs, exact whitespace and Unicode, multiline text beyond
ordinary settings constraints, every truncated prefix of a sample asset,
malformed/version/overflow/embedded-NUL/trailing-data and graph-identity
negative inputs, guarded paths, rollback under allocation failures, and
runtime creation from the loaded descriptor after asset destruction.

An editor/asset browser and verified native game adapter that starts dialogue
from authored interaction, dispatches real UI choices, and applies consequences
to campaign state are separate integration gates. An HDLG file does not alone
constitute a playable game chapter or visual acceptance.
