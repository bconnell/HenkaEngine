# Persistence

Henka Engine includes a small local-first persistence layer for settings and early project state.

## Intended use

The current persistence layer supports sandbox preferences, camera state, simple local project settings, and early external game projects that benefit from a readable text format. It is not a complete shipped-game save system.

Henka separates two persistence concepts:

- `henka_settings` for preferences and workspace state
- `henka_save_data` for local runtime or game-state snapshots

## File format

Settings files use a bounded `key=value` format.

```text
grid_visible=true
wireframe_enabled=false
mouse_sensitivity=0.002500
camera_position_x=0.000000
```

Blank lines and comment lines beginning with `#` or `;` are accepted when loading. Saved files are rewritten as plain records, so comments are not preserved.

Embedded NUL bytes are rejected even when the bytes before them form valid
records; they are never treated as an end-of-text marker.

Keys use ASCII letters, digits, `.`, `_`, and `-`. Values may contain ordinary printable text but not control characters, tabs, carriage returns, or newlines. These restrictions prevent one setting from adding unintended records.

## Transactional behavior

Settings loads are transactional. The complete file is parsed into a temporary object first. An unreadable, malformed, unsafe, or overlong file returns an error and leaves the destination unchanged.

Save-data loads follow the same rule. The version, scene id, full camera pose, and every boolean flag must validate before the destination changes.

Writes use a same-directory temporary file. Henka flushes the completed temporary file and replaces the destination only after the write succeeds. A failed write does not intentionally truncate the previous destination file.

## Paths and save slots

`henka_path_resolve` remains a generic path joiner for trusted callers that intentionally need absolute inputs.

`henka_path_resolve_confined` accepts safe relative paths only. It rejects absolute and UNC paths, traversal segments, empty segments, Windows reserved device names, trailing spaces or dots, control characters, and invalid Windows path characters. Separators are normalized to `/`.

This is lexical confinement. Applications that expose writable directories to untrusted users must also control symlinks and filesystem permissions.

Asset resolution uses the confined helper, so engine-managed asset loads require paths beneath the configured asset base directory.

Save slot names use 1-64 ASCII letters, digits, `_`, and `-`. Reserved device names are rejected. A valid slot produces a path such as:

```text
user/saves/slot_a.save
```

## Numeric validation

Integer settings outside the C `int` range fall back to the caller-provided default. Floating-point settings must parse completely and be finite. Save-data camera positions and angles must also be finite.

## Current sandbox behavior

The sandbox stores local settings in:

- packaged run: `user/sandbox3d.settings` beneath the package root returned by
  `Get-HenkaPackageRoot`;
- development run: a `user/` folder beside the executable under the build root
  returned by `Get-HenkaBuildRoot`.

The sandbox persists display, camera, input, and workspace state. Short status messages are session-only.

## Versioned content formats

The key/value settings and save-slot layer is distinct from the versioned binary content and runtime snapshot contracts. The following formats have explicit owners; a separate asset is not automatically bound to a project or a Scene Document.

| Format | Current writer | Authority and supported boundary |
| --- | --- | --- |
| `.hscene` / HSCN | v28 / v29 / v30 / v31 / v32 / v33 / v34 / v35 / v36 / v37 / v38 | [Scene Authoring Architecture](scene-authoring-architecture.md); bounded authored scene, hierarchy, supported components and environment. Reads v1-v38; v38 adds four bytes of opt-in spherical cloud geometry after lunar phase before the scene name, preserving prior planar writer forms. Earlier scenes default to planar. Optional native geometry metadata references were added in v28. v29 stores sparse extended local-light IDs and values. v30 stores authored initial precipitation as twelve finite floats after the counted light extension (which may be empty in v30). Older scenes default to zero; v31 adds an eight-byte pinned direct parent document ID only on flagged interaction proxy objects, and includes the v30 weather block (zero allowed). v32 admits the oriented-box shape (including disabled authored colliders) in the existing physics record and retains the v31 wire layout. v37 admits static native-source triangles with a structurally referenced material-only sidecar; its v36 profile suffix permits zero entries for this combination. The native project owner validates the canonical sidecar before publication. v36 appends a counted, stable-ID sparse spotlight upper-cutoff extension (unit perpendicular up vector, two finite ordered signed angles); earlier scenes default to circular. v35 admits static native-source triangle colliders in the existing physics record; earlier forms reject that shape. v34 adds per-slot texture descriptors for nondefault overrides. v33 conditionally adds the hinged-door record; without a hinged door, all earlier conditional wire forms remain unchanged. |
| HAMS | v8 | [Authoring Mesh](authoring-mesh.md); editable mesh topology, UV seams, capacities and material bindings. Reads supported v2-v8. |
| `.hprefab` | Versioned | [Current Capabilities](current-capabilities.md#prefabs--reusable-scene-objects); reusable source snapshot and provenance. |
| H2TM | v1 | [2D foundations](2d-foundation.md#canonical-tile-layer-payload); one canonical sparse tile layer, not complete scene persistence. |
| H2TS | v1 | [2D foundations](2d-foundation.md#tileset-metadata-and-terrain-rules); exact atlas grid, collision overrides and terrain rules. Optional HSCN v22+ reference. |
| HAG2 | v1 | [Animation graph assets](animation2d-asset.md); authored state graph, not live playback state. |
| H2PW | v4 | [2D foundations](2d-foundation.md#portable-physics-checkpoints); explicit world checkpoint, reads v1-v4 (including legacy v1-v3), no native handles. |
| HWTK | v1 | [Advanced sky and weather](advanced-sky-weather.md#persistent-weather-assets-and-explicit-playback); authored weather timeline, not an automatic scene scheduler. |
| HCLK | v1 | [Advanced sky and weather](advanced-sky-weather.md#persistent-celestial-clock-asset); explicit astronomical clock. |

Version and length validation, bounded storage and transactional publication apply to the declared format contracts. CRC fields detect corruption, not malicious modification or origin; not every format has a CRC. Explicit file replacement does not imply power-loss durability or symlink-aware confinement. Consult each format owner before migration or use in external games.

## Not provided by this layer

- cloud saves
- telemetry or analytics
- encryption
- registry storage
- binary serialization
- a general content database
- symlink-aware filesystem sandboxing
- per-game save-slot UI
- general-purpose autosave or background save loops

The Sandbox Terrain editor is a bounded exception: during normal editor runtime
it schedules a dirty-only transactional save of CPU-resident Terrain regions
every ten seconds. Capture and smoke modes do not schedule this persistence;
external games still need their own save policy and broader scheduling model.

External games should define their own save policy, migration strategy, backup behavior, and data layout. The current Henka layer is a hardened local foundation. It is not a complete save system for shipped games.

HSCN saves now require exclusive creation of the existing sibling `.tmp` path. A pre-existing temporary causes failure without modifying it or the saved document. This mirrors HAG2, H2PW and H2TM temporary ownership; it is not a general multiwriter transaction lock. The native Scene Document regression covers collision, baseline preservation and successful retry after the fixture owner removes its temporary.

The shared create-only publication primitive publishes an already complete, closed, caller-owned regular file by a same-filesystem hard link. A pre-existing destination is never replaced. The prepared name remains caller-owned and is removed by the caller; after publication its content must not be modified. Filesystems without hard-link support fail closed. This protects visibility of complete files, not power-loss durability or untrusted-root symlink confinement. A cleanup failure can leave the owned temporary name; existing temporary collision guards prevent unsafe retry. The actual POSIX primitive and exclusive publication regression were executed under GCC C17 strict warnings, ASan and UBSan; Windows Debug and Release execution of the native create-only publication regression also passes.

Directory creation verifies that preexisting path components are directories. A regular file cannot be accepted as a storage root. Animation and tileset asset file operations share bounded file I/O and exclusive sibling-temporary publication; format-specific validation and create-versus-replace semantics remain independent.
