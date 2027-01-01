# Scene Authoring Architecture

> **Status:** Game Authoring Foundation architecture

This document defines the durable ownership, identity, persistence, Play-session, and input boundaries used by Henka's current scene-authoring foundation.

## Contents

- [Object identity](#object-identity)
- [Scene Document ownership](#scene-document-ownership)
- [Runtime materialization](#runtime-materialization)
- [Project entry selection](#project-entry-selection)
- [`.hscene` representation](#hscene-representation)
- [Authored components and runtime state](#authored-components-and-runtime-state)
- [Play-session lifecycle](#play-session-lifecycle)
- [Input ownership](#input-ownership)
- [Module boundaries](#module-boundaries)

## Object identity

One authored object has two identities with different lifetimes.

| Identity | Owner | Lifetime | Serialized |
| --- | --- | --- | --- |
| `henka_scene_document_id` | Scene Document | Stable across save/load and editor sessions | Yes |
| `henka_entity` | Runtime scene | Generation-checked runtime lifetime | No |

Duplicating an authored object allocates a new persistent Scene Document ID.

The Sandbox adapter maintains a bounded mapping from persistent IDs to current runtime entities. The Scene Document remains the authoring authority.

### Binding after reload

Bindings are restored by persistent ID first.

A missing ID may use a unique authored object name as a bounded recovery key. Ambiguous names reject the candidate document and preserve the active state.

## Scene Document ownership

The Scene Document contains pure authoring data.

It owns:

- bounded object records;
- source references;
- transforms;
- renderer references expressed as authoring values;
- authored component values;
- persistent object identity.

Runtime resources remain under their existing subsystem owners.

The Scene Document stores no:

- renderer resource pointers;
- asset-manager entry pointers;
- physics body handles;
- UI state;
- raw runtime pointers;
- `henka_entity` handles.

### Source references

Source references use explicit kinds:

- **None**
- **Primitive** with validated primitive parameters
- **Authoring mesh** with a confined project-relative source path
- **Asset** with a confined project-relative asset reference and asset kind

### Authored interaction data

Interaction authoring uses `henka_interaction_desc` values.

### Authored physics data

Physics authoring stores value-only component data that can be translated into `henka_physics_body_desc` for the existing `henka_physics_world` runtime.

## Runtime materialization

The runtime materialization layer resolves Scene Document references through existing production systems:

```mermaid
flowchart LR
    Doc[Scene Document]
    Resolve[Materialization]
    Assets[Asset Manager]
    Mesh[Authoring Mesh Loader]
    Scene[henka_scene]
    Physics[henka_physics_world]

    Doc --> Resolve
    Resolve --> Assets
    Resolve --> Mesh
    Resolve --> Scene
    Resolve --> Physics
```

Asset-manager resources remain manager-owned borrowed objects.

A failed materialization keeps the active scene intact. Candidate state is validated before publication. During one native project Open or Reload transaction, identical resolved HAMS source paths share the newly materialized immutable render geometry and its local picking bounds. Each placement still owns its independent transform, material and scene state; editor and Play geometry replacements affect only their target entity. The existing coordinator tracks each unique owned mesh, retains old meshes still borrowed by non-document entities, and discards candidate-only meshes on rollback. The temporary path index is cleared at the end of each transaction so a later reload reads current source bytes. If the optional index cannot be allocated, the ordinary independent materialization path remains available. Simultaneous presentation updates resolve all explicit parent and child transforms against the candidate hierarchy, independent of argument order; implicit descendants retain their local transforms. Invalid component poses reject the transaction.

## Project entry selection

Game Authoring saves a bounded `henka.project` file beside the selected scene.
The manifest stores a schema version and one confined `startup_scene` path. It
selects the Scene Document to open; it does not duplicate Scene Document
objects, runtime state, or subsystem-owned resources. Optional `player_mode`,
`player_controller_id`, and `player_eye_height` identify an explicit root
Character Controller in the startup scene; no player is guessed from a name
or array order. The legacy default is `free_fly` (no ID or eye setting).
Malformed settings reject project load before publication. A syntactically
valid binding may be repaired in the editor, but invalid actor identity fails
Play before publishing runtime state. A startup-scene switch with the binding
still set is rejected so document-local IDs cannot silently transfer to a
new scene; the move transaction retains the original scene's identity.
For configured editor Play, the same controller eye and actor identity own
the game view. Hiding Tools enables gameplay input, showing Tools makes
the player input neutral, and stopping the isolated Play scene restores
the prior editing camera. An unbound project's editor observer is unchanged.

For an unbound project, Save As selects the newly saved scene as startup.
An active explicit player binding prevents a startup-changing Save As until
that binding is explicitly revised. Open Scene also provides a Startup action that validates the selected scene and stages a project-setting
change; it leaves the active Scene Document, runtime scene, and saved scene file
unchanged. The draft is committed with Save or reverted through Discard; Cancel
retains it. Opening a scene changes the active document without changing the
project startup selection.

When `henka.project` is absent, the coordinator uses its existing scene path
for compatibility. A malformed manifest, unsafe startup path, or missing
selected scene fails before candidate publication and leaves the active Scene
Document and runtime scene unchanged. The manifest and `.hscene` files use the
existing confined-path and atomic settings/document persistence boundaries.

Delete Scene is separate from document replacement and project startup
settings. Its authoring preflight rejects the active scene and the configured
startup scene before the confined single-file deletion transaction runs. The
UI requires confirmation; cancellation leaves the target and authoring state
unchanged. Confirmed deletion is permanent and is not part of Game Authoring
undo/redo.

The public project-open entry point reads the manifest into a newly created
runtime scene and authoring coordinator. It materializes fresh runtime entity
bindings for the persisted object IDs, applies authored objects, hierarchy, and
camera state through the existing bridge, and returns neither output until the
candidate is fully validated. Project open therefore supports a real
close/reopen/edit/save/reopen cycle without reusing stale runtime entities or a
caller-held scene path. It requires a valid `henka.project`; the compatibility
fallback above remains specific to in-session `load`.

## `.hscene` representation

The original HSCN v1 format used a deterministic little-endian binary format.

The format matches the repository's existing bounded persistence model: explicit fields, versioning, checksums, bounded records, candidate validation, and atomic replacement.

### Historical V1 record contract

The V1 record contract provided:

- a documented header containing magic, format version, header size, payload size, object count, and checksum;
- explicit field encoding;
- fixed bounds for object count, strings, references, and total file size;
- canonical object ordering;
- canonical field ordering;
- finite-number validation;
- enum validation;
- ID validation;
- path validation;
- cross-reference validation;
- rejection of truncated, trailing, or V1-invalid records;
- candidate-first transactional loading;
- same-directory temporary writes followed by platform-aware atomic replacement.

Native C struct layouts and pointers are never serialized.

### Inspection

The public document API provides bounded inspection data for tooling, including:

- header information;
- version;
- object IDs;
- source kinds;
- authored component presence.

### Historical V1 migration note

The V1 implementation rejected newer unsupported format versions. Its note
about possible future migration is historical; current writer and reader
versions and compatibility behavior are described in the current-format
section below.

Semantic round-trip tests are part of the format's release requirements.

## Authored components and runtime state

The Inspector edits the Scene Document and its current authoring representation only while the editor is in an authoring state.

Component changes follow a candidate transaction that publishes dependent scene, bounds, material, and collider updates together.

### Physics

Authored physics data includes:

- body type;
- collider shape and dimensions;
- trigger state;
- collision masks/layers;
- material values.

Runtime-only physics state includes:

- body IDs;
- contact history;
- Play-generated velocities;
- runtime pointers.

### 2D runtime and authored-state boundary

Scene-owned sprite components share the canonical entity identity and transform. HSCN v20 introduced optional authored sprite values; v21 added H2TM layer and atlas references; v22 added H2TS terrain and collision metadata references; v23 added an authored player controller and graph binding; v24 added camera profiles, repeating parallax and 2D light objects; v25 added sprite particle emitters; v26 added independent HAG2 sprite animation bindings; and v27 added authored 2D controller and H2PW world bindings. Runtime resource keys are not persisted. The conventional 3D bridge rejects authored sprites, tile-layer and 2D lighting objects; the dedicated 2D presentation consumer remains an opt-in preview. Prefab capture refuses unsupported runtime sprite components. The opt-in exclusive 2D physics scene link resolves stable body IDs against scene identities; the Sandbox bridge resolves persistent document object IDs and rejects competing authored 3D physics/controllers, parented objects and active Play. Conventional Play and binding changes are rejected while that link is active. The application owns the link lifetime and explicit H2PW checkpoint operations. This is not an automatic production 2D Play scheduler or editor component. See [2D foundations](2d-foundation.md).

### Interaction

Authored interaction data includes:

- enabled state;
- prompt;
- interaction distance.

The existing scene interaction descriptor remains the runtime contract.

## Play-session lifecycle

Play is owned by a focused Play-session module.

```mermaid
stateDiagram-v2
    [*] --> Stopped
    Stopped --> Running: Start
    Running --> Paused: Pause
    Paused --> Running: Resume
    Paused --> Paused: Step
    Running --> Stopped: Stop
    Paused --> Stopped: Stop
    Running --> Failed: Runtime failure
    Paused --> Failed: Runtime failure
    Failed --> Stopped: Cleanup
```

### Start

Starting Play:

1. validates authored scene data;
2. clones the authored scene into an independent runtime scene;
3. preserves the persistent-ID mapping needed by runtime systems;
4. materializes runtime bodies against the runtime scene;
5. borrows existing renderer-owned resources through their normal ownership contracts.

### Run, pause, resume, and step

The Play session owns runtime lifecycle state and bounded fixed-step progression.

### Stop

Stopping Play:

1. destroys runtime bodies and Play-owned runtime resources;
2. discards the isolated runtime scene;
3. retains authored Scene Document state unchanged.

### Authoring lock while Play is active

Scene mutations, Save Scene, and Reload Scene are rejected while Play is running or paused.

Runtime transforms, velocities, contacts, body IDs, and other simulation state are excluded from authored persistence.

Materialization and fixed-step failures move the Play session into a failed state. Cleanup retains authored state.

### Scene-local billiards binding and checkpoint

A scene that already owns a native physics table can add the following optional
settings to its existing routed manifest:

```text
runtime_scene.<token>.billiards.table=<interactive object ID>
runtime_scene.<token>.billiards.surface=<static triangle cloth ID>
runtime_scene.<token>.billiards.cue=<dynamic sphere ID>
runtime_scene.<token>.billiards.ball.1=<dynamic sphere ID>
# Continue every numbered ball through ball.15.
runtime_scene.<token>.billiards.pocket.1=<static triangle liner ID>
# Continue every numbered pocket through pocket.6.
```

All 24 distinct IDs are required. Partial bindings, duplicate fields, invalid
numeric suffixes, incompatible objects and conflicting interaction ownership
are rejected. The 16 spheres must have matching positive radius, mass and
collision filters; the static cloth and liners must use the verified native
triangle-collider path. The table interaction cannot have its own behavior.
The existing Play world and query authority validate reach and score an object
ball only once when a real liner contact occurs wholly below the cloth.
A blocked cue spot is not overwritten. Explicit restart atomically resets
all selected balls and preserves unrelated bodies.

While practice is open the player owns a modal input context, retains the
physical actor location and audio listener, and renders the real table from
a temporary overhead camera. Leaving restores the actor camera without
triggering a second global Escape action. The current round is committed
to the existing scene-local State store under the un-scripted table ID and
a reserved native identity. Versioned records bind all 24 IDs and preserve
the score, scratch status and actual body poses and velocities. A partial
or mismatched record fails closed during unpublished Play startup. Native
practice does not implement opponents, competitive foul rules or multiplayer.

### Scene-local air hockey binding and checkpoint

The optional native planar practice binding uses exact stable document IDs:

```text
runtime_scene.<token>.air_hockey.table=<interactive surface ID>
runtime_scene.<token>.air_hockey.puck=<round puck ID>
runtime_scene.<token>.air_hockey.player=<round paddle ID>
runtime_scene.<token>.air_hockey.opponent=<round paddle ID>
runtime_scene.<token>.air_hockey.rail.1=<rectangular side rail ID>
# Continue every numbered rail through rail.6.
runtime_scene.<token>.air_hockey.goal.1=<hidden goal sensor ID>
runtime_scene.<token>.air_hockey.goal.2=<hidden goal sensor ID>
```

The 12 IDs must be distinct. Visible bodies use authored axis-aligned bounds,
with circular mover footprints and rectangular rails; the goal sensors are
hidden. Planar coordinates use centimetres inside the existing 2D world to
retain a positive lightweight puck inertia. Solver candidates and the three
native scene transforms are published only after complete validation. Explicit
matching interaction settings on visible bound pieces can resolve the actual
nearest hit to the table, whose availability and reach remain authoritative;
unrelated geometry does not delegate interaction. The modal camera and input
do not relocate the actor. The 33 versioned scene-local records identify every
bound object and preserve the scores, mover poses, and velocities. Partial or
mismatched checkpoints are rejected. The existing progress store commits these
and other native recreation records transactionally.

### Scene-local native foosball practice binding

A routed scene may opt into the shared 3D table practice using distinct
stable document IDs. Rail order is left side, right side, near-left,
near-right, far-left, far-right; goals are near then far. The 38 numbered
actors are grouped by row in order along the field, each shaft then grip
then its figures (1, 2, 3, 5, 5, 3, 2, 1).

```text
runtime_scene.<token>.foosball.table=<interactive field ID>
runtime_scene.<token>.foosball.ball=<ball ID>
runtime_scene.<token>.foosball.rail.1=<left rail ID>
# Continue through rail.6.
runtime_scene.<token>.foosball.goal.1=<hidden near sensor ID>
runtime_scene.<token>.foosball.goal.2=<hidden far sensor ID>
runtime_scene.<token>.foosball.actor.1=<first shaft ID>
# Continue through actor.38.
```

The actual native bounds define the playing surface, goal openings, rail
enclosure, centered figure colliders, shaft/handle stops and ball radius.
Visible bound parts may share the table's interaction prompt and range;
a nearest hit delegates only to the available native table. The isolated
table world uses the existing shared native 3D solver, and linked actor
transforms commit through the same fixed-step transaction. Real swept
goal events, complete mouth clearance and the outward crossing govern
scoring, not a decorative object or an arbitrary distance threshold. A ball
that first crosses above the goal cannot score later by falling into the
trigger from outside. Rails must cover the resting ball envelope. A dead ball awaits an explicit
serve rather than moving invisibly in the scene. Native versioned local
state binds all 48 IDs and stores 113 values covering ball pose/velocities,
rod shift/angle, goals and serve status; incomplete or wrong-authority
records refuse unpublished startup. Recreation saves share the existing
state transaction. The authored scene, actor position and unrelated
progress remain outside the table's authority.

### Resource-admitted 3D object inventory

Native document objects and 3D editor/Play bindings are not restricted to
the former 1,024-object fixed inventory. Checked allocation grows owned
arrays according to actual demand, with the existing runtime handle and
wire-format representability boundaries. A document can preflight storage
without altering authored IDs or serialized content. Candidate loading grows
from records as they are decoded, rather than trusting an unverified object
count to allocate the entire inventory. Exact-size document copies and
preflighted coordinator/bridge/Play storage preserve transaction ownership and
failure rollback. The existing confined file-size admission is unchanged.
The legacy 2D preview/tile-layer consumers remain separately bounded; this
change makes no claim about those systems.

## Runtime hierarchy foundation

The public runtime scene supports a bounded parent/child relationship using the
same generation-checked `henka_entity` handles used for ordinary scene access.
Each entity retains a local transform and a derived world transform. Local
updates propagate through the active subtree, while world-transform updates
derive a validated local transform relative to the current parent.

Reparenting explicitly selects `HENKA_SCENE_PARENT_KEEP_LOCAL` or
`HENKA_SCENE_PARENT_KEEP_WORLD`. Invalid parents, stale handles, cycles, and
updates that would make a bounded TRS transform non-representable are rejected
before the relationship changes. The current TRS foundation accepts uniform
parent scale for hierarchy composition; shear-producing non-uniform parent
scale is not approximated. Scene Document insertion, reparenting, parent
pose edits and Save share the same parent-scale admission, so new authored
links cannot publish a hierarchy that this bounded runtime rejects. Historical
structurally readable files remain available for explicit repair. Destroying a parent promotes its direct children to
roots while preserving their world transforms, and stale parent handles cannot
be reused.

New Scene Document object insertion and editing share the scene runtime's
pose admission, including its existing planar-transform exception. This
prevents an accepted authoring edit from creating a scene that the current
runtime cannot present. Actual small geometry remains authorable at identity
scale; this check imposes no new geometry-size constraint and does not expand
the runtime's current transform domain. Historical structurally readable
documents retain their original pose data for explicit recovery. Save rejects
runtime-inadmissible object poses before touching the destination, rather than
silently coercing their scale or publishing an unopenable project.

Since HSCN v28, Scene Documents persist an optional confined native authoring metadata reference alongside
its authoritative geometry source. Metadata does not replace the HAMS mesh and
is absent when reading v1-v27. Normal Save and Save As stage the optional
metadata generation together with committed geometry; Open restores the stored
modifier recipe and working paint layers before publishing the editable owner.
Unchanged geometry and metadata retain their exact source identities only
when the disk HAMS canonical bytes and metadata map still match the owner
checkpoint. Changed or missing generations are replaced by new immutable
references without clobbering the old files. Missing,
aliased or malformed metadata blocks restoration rather than discarding edits.
The version-2 metadata contract also separates an applied indexed paint tile
from the working layers. For a native file-backed basic-lit material definition,
Open reconstructs the definition and applied texture through existing asset
loaders. Version-3 metadata embeds the existing native material definition schema
for basic-lit runtime definitions with durable texture dependencies, distinct
from instance overrides. Fresh asset managers reconstruct the exact base and
reject identity collisions without changing existing definitions. Recreated
editor bindings derive effective differences from the restored base rather
than resetting visible paint; an override equal to the base is not separately
encoded. Unsupported
shader/texture authorities and mismatched paint recipes are refused. Rigs,
animation clips and persistent undo history remain outside
this scene metadata contract.

Terrain-inclusive Reload retains the same live scene/world addresses and
terrain rollback owner. It stages replacement native editable owners in the
coordinator's cloned scene, preflights the same registered owner set and
contact-free static box bodies, then publishes scene, document, box state and
owners without allocating in the final body/owner phase. A failed prepare or
publish restores the prior scene, document, terrain samples and history.
New/remapped owners, active edit gestures, unsupported bodies, contacts,
joints or transforms/bounds changed on an unlisted linked body are rejected
before publication. Broader structural and contact reconciliation remain open.

Explicit renderer material scalar overrides use the same value projection and
validation contract as the runtime material. Unsupported values (including
roughness below the current numerical microfacet floor of 0.045) fail before
a scene is published instead of saving a scene that cannot subsequently play.
Inactive legacy scalar snapshots remain non-authoritative; the engine does
not silently clamp an authored override or change its intended appearance.

HSCN v38 persists opt-in spherical cloud geometry; HSCN v37 persists the native material-metadata triangle collider combination; v36 separately persists optional spotlight upper cutoff by stable light ID, otherwise preserving the earlier content-dependent writer versions. HSCN v35 persists static native-source triangle colliders using the existing physics record. HSCN v34 persists custom texture descriptors on material instance overrides. HSCN v33 persists opt-in hinged-door motion configuration and explicit oriented-box collider configuration, including a disabled authored oriented-box shape, as well as v31 decorative interaction proxy parent identities and v30 authored initial precipitation and the v29 extended local lights, lunar phase, cloud and aerial perspective values alongside the bounded scene-level name, parent IDs, an
optional authored scene camera, the value-owned
Character Controller component, pointer-free inline renderer material state,
supported non-terrain material-instance texture overrides by confined source
path, value-owned scene environment settings, direct lighting, fog, local-light
descriptors, reflection-probe volume descriptors, prefab-instance provenance,
and explicit non-root prefab local-transform override metadata. It validates
references, cycles, camera values, controller values, renderer values,
environment values, scene render settings, and render-resource values during
load. The reader explicitly accepts HSCN v1 through v38 and applies defaults
for fields absent from older versions without rewriting the source file.
The writer emits v38 when spherical cloud geometry is authored, otherwise v37 when a native triangle collider references native material metadata, otherwise v36 when an authored spotlight upper cutoff is enabled, otherwise v35 for native-source triangle colliders, otherwise v34 for nondefault texture descriptors, otherwise v33 only when an authored hinged door is enabled, otherwise v32 when an object has the explicit oriented-box shape, otherwise v31 for an interaction proxy parent ID, v30 for nonzero authored precipitation, v29 for a nonempty sparse local-light extension, and v28 without these extensions. v33 adds a flagged object-local record of seven 32-bit fields (six finite floats and a positive duration in fixed ticks), preserving exact earlier conditional forms. v32 retains the v31 wire layout and admits the explicit oriented-box shape value in the existing physics record; half extents and world-space collider offset retain their existing semantics. Earlier readers reject v32; the current reader rejects an oriented-box shape under v1-v31 and rejects unrecognized shape values without replacing the active document. v29 appends a nonzero count and ascending distinct slot IDs beyond the four legacy slots after the scene-name field; each record includes its full active light descriptor, including the independently enabled flag. v30 permits a zero light count and appends twelve little-endian floats (rain, snow, wind x/y, rain offset x/y/z, snow offset x/y/z, storm strength, storm phase). Unknown, duplicate or malformed slots, nonfinite/out-of-range weather values and invalid/truncated lengths fail closed before replacing the document. Pre-v30 scenes default to zero precipitation. HSCN v37 permits the previously forbidden native triangle collider and material metadata combination and retains the v36 suffix (the profile count can be zero when that combination is present). Earlier readers reject the combination. The native project owner enforces canonical material-only metadata before publish and Play; Scene Document does not inspect project files. HSCN v36 appends a nonzero count and ascending distinct active light slot IDs (inline or extended) with the optical up vector and two signed fade angles after the weather block. Invalid, missing, duplicate, non-spot or noncanonical profiles fail closed. Earlier scenes default to circular spotlights and retain exact lower-version bytes. This is a native API authoring boundary; graphical light-profile controls are not yet claimed. Utility Settings provides authored rain, snow, storm and horizontal wind adjustments, phase reset and clear; these edit the active scene only when Play is stopped. Save persists the descriptor; the isolated Play clock advances the clone, leaving authored data unchanged.
V31 retains the v30 weather block (zero weather is valid) and stores an unsigned 64-bit stable direct parent ID immediately after the existing interaction prompt for each explicitly flagged proxy object. Unflagged objects retain their prior layout. The Interaction inspector stages Bind Parent Use / Clear Parent Use through ordinary Game Authoring history. A proxy is a noninteractive decorative child expressly pinned to its actual direct parent; graphical activation requires actual rendered child mesh geometry, and a visible explicitly interactive parent assembly may intentionally omit its own renderer; disabled, hidden, helper, stale or excluded parent fails closed, with no recursive ancestor delegation. The exact nearest geometry remains authoritative, unrelated nearer geometry blocks, and the HUD availability preflight tests the child's bounds but evaluates its pinned parent's range. Clear before reparenting or deleting an owner while the proxy would survive; deleting an entire validated subtree leaves no dangling proxy. Older documents default to no proxy; no legacy click-through.
Scene names are stored by v17 and later; earlier files use the `Untitled Scene` default.
Weather uses a 48-byte v18 extension before the scene-name field; v1-v17 load disabled clouds and zero aerial extinction. HSCN v19 inserts a bounded four-byte lunar dark fraction after weather and before the name; v1-v18 default to a fully illuminated Moon. HSCN v38 inserts a four-byte cloud geometry enum after lunar dark fraction and before the name. Values are planar (0) and spherical (1); the latter requires nonnegative cloud base height. v1-v37 load planar geometry, and planar scenes retain the exact prior conditional writer bytes. The v38 wire form includes the existing weather and spotlight suffixes. Utility Settings exposes Clouds On/Off and Planar/Curved controls for procedural sky while Play is stopped.
Version-gated migrations include the v7 controller default, v8 controller
payload with v9 renderer defaults, v10 environment with default direct
lighting/fog/local-light/probe settings, and v11 direct-lighting/fog payload
with default local-light/probe settings. Legacy documents without an authored
camera or environment remain valid and expose no authored value for the
missing field. Borrowed HDR texture resources and renderer-owned captured GPU
resources remain runtime-owned and are not serialized as document state.
The Sandbox Object Details > Hierarchy group provides an explicit parent
picker and Unparent action for registered scene objects. It presents stable
runtime entity identities beside display names and routes Keep Local and Keep
World operations through the Game Authoring coordinator. The coordinator
preflights the operation on a cloned production scene, then publishes the
parent ID and resulting world transform through the existing Scene Document
and runtime bridge. The controls are presentation state; the Scene Document
remains the hierarchy authority. The Game Authoring coordinator owns a bounded
authored-object transaction history for hierarchy edits and other supported
Scene Document object updates, and replays undo/redo through the same
transactional document/runtime bridge. Native mesh, material, terrain, and
workspace histories remain separate subsystem owners. Durable project
manifests, cross-subsystem history, and participation by every runtime
subsystem remain open work.

## Input ownership

### Scene View navigation

Scene View right-mouse navigation is application-local.

A press inside Scene View creates an interaction candidate. Movement beyond the four logical-pixel threshold commits the pan and retains ownership until release. Camera and navigation-target movement use `henka_camera_pan_target`.

Higher-priority interaction owners include:

- panels;
- active transforms;
- engine mouse capture;
- automation input ownership;
- other explicit editor transactions.

A click that stays within the drag threshold preserves the existing context-click behavior.

### Automation input

When automation ownership is enabled, the platform uses a separate logical pointer state and accepts bounded fully parsed events from the configured test stream.

During automation ownership:

- main-window physical pointer motion is ignored by application interaction;
- physical mouse buttons are ignored by application interaction;
- physical wheel input is ignored by application interaction;
- ordinary physical keys are ignored by application interaction;
- physical `Escape` remains the emergency abort;
- focus loss releases held logical buttons and keys;
- malformed automation events fail closed and request shutdown;
- engine teardown releases automation ownership.

The packaged PowerShell gate uses this logical stream for deterministic interaction validation.

## Module boundaries

Substantial behavior belongs in focused engine or Sandbox modules.

The Sandbox executable remains the composition root. Current scene-authoring work is split across focused boundaries for:

- Scene View navigation;
- persistent-ID mapping;
- Inspector component transactions;
- Play-session lifecycle;
- runtime materialization;
- persistence and validation.

Large unrelated `main.c` rewrites are outside this architecture direction.

The dedicated `henka_scene_document2d` presentation projection owns a derived canonical scene, bidirectional object/entity lookup and a deduplicated atlas binding table. It borrows the existing asset manager, requires a canonical 2D authored camera, and publishes only after complete validation. The conventional 3D editor remains a separate consumer; gameplay and editor mode integration are not established by this projection.
