# Current Capabilities

This is the detailed, code-backed inventory for the current Henka Engine checkout. It records implemented foundations and their boundaries without turning the public README into an implementation ledger.

README capability statuses are maintained in the small public contract at [capability-statuses.tsv](capability-statuses.tsv); each entry names the authoritative section below. The cross-path evidence summary is maintained in the [engine completion matrix](engine-completion-matrix.md).

> **Reading rule:** This document separates implemented capability from incomplete or planned work. A long list of foundations does not imply production readiness.

## Contents

- [Core / Platform](#core--platform)
- [Renderer](#renderer)
- [Assets / Materials](#assets--materials)
- [Scene / Camera](#scene--camera)
- [Editor Workspace](#editor-workspace)
- [Game Authoring Foundation](#game-authoring-foundation)
- [Modeling / Content Authoring](#modeling--content-authoring)
- [Scripting / Behaviors](#scripting--behaviors)
- [Terrain / World](#terrain--world)
- [Physics](#physics)
- [2.5D](#25d)
- [2D](#2d)
- [Networking / Dedicated Server](#networking--dedicated-server)
- [Persistence](#persistence)
- [External Project Support](#external-project-support)
- [Testing / Packaging](#testing--packaging)
- [Audio](#audio)
- [Known Gaps](#known-gaps)

## Core / Platform

### Available

- Henka is written in C17 and configured with CMake.
- The repository builds the graphical `henka` library, renderer-independent `henka_runtime` library, `henka_sandbox3d` sample, dedicated-server host, and `henka_tests` target.
- Public runtime contracts use bounded checked growth, finite-value checks, generation-checked 64-bit scene identities, explicit ownership, and transactional replacement where a failed operation must retain the prior state.

### Platform boundary

- The validated development and packaging path targets 64-bit Windows with MSVC and PowerShell-compatible scripts.
- SDL3 is behind the platform boundary.
- Other operating systems are not currently claimed as supported.

See [architecture.md](architecture.md), [runtime-foundations.md](runtime-foundations.md), and [platform-support.md](platform-support.md).

## Renderer

### Available

- The Sandbox exposes Wireframe, Solid, Material Preview, and Rendered Scene View policies through the OpenGL renderer path.
- Rendered mode consumes imported PBR materials, scene lighting, HDR targets, bounded environment/IBL fallbacks, directional and bounded local-light shadows, fog, bloom, tone mapping, AO, and a temporal reconstruction foundation. The local spotlight path uses phase-continuous comparison filtering on the existing shared depth map: the 3×3 kernel is preserved at texel centres and interpolated between centres without increasing shadow-map storage. Native numerical tests exercise comparison, fractional phase, border and bias behavior. This does not raise map resolution or claim elimination of all shadow aliasing.
- Scene-owned render settings, environment, value-owned local lights, and reflection probes persist through the current content-dependent Scene Document HSCN v28-v38 writer and v1-v38 reader and are consumed by Play and packaged Rendered startup within the bounded renderer scope.
- The renderer boundary is isolated from renderer-independent runtime and authoring data.

### Remaining hardening

These rendering paths remain subject to broader manual visual validation.

See [architecture.md](architecture.md) and [runtime-foundations.md](runtime-foundations.md).

### Advanced sky and weather

The procedural environment includes solar and lunar direction, clouds and aerial extinction, transient rain/snow/storm presentation, live IBL, celestial shadow selection, shared star radiance, rendered lunar phase, deterministic HWTK weather tracks and HCLK astronomical clock assets. HSCN v18 introduced cloud and extinction fields, v19 lunar phase, and v30 authored initial precipitation. The current Scene Document preserves those values, but not the weather timeline or clock asset binding. Sandbox3D Utility Settings exposes the complete initial precipitation descriptor through exact-value fields; native editor input, save, cold reopen and independent readback passed on the Linux software-rendered fixture. Integrated timeline binding and weather edit history remain open. The optional weather workbench is experimental. Astronomical starfield integration, calibrated scattering, precipitation accumulation, production editor controls, integrated authoring/playback, and representative physical-GPU performance/visual acceptance remain open.

See [advanced sky and weather](advanced-sky-weather.md).

## Assets / Materials

### Available

- Bounded glTF/GLB import covers scene roots, node transforms, meshes, cameras, punctual lights, and shared PBR material dependencies. Authored node quaternion rotations are retained, and hierarchical TRS and equivalent matrix transforms are covered by a native loader regression; missing rotations use identity, while zero and malformed rotations are rejected without replacing an already loaded scene.
- OBJ loading supports bounded local files, finite positions, optional UVs/normals, positive and negative indices, and basic fan triangulation.
- Asset metadata and texture dependencies are manager-owned.
- Missing textures and supported OBJ failures use visible, validated fallbacks; hard failures propagate when a safe fallback is not valid.
- Material instances support validated scalar/vector, alpha-mode, and semantic-texture overrides, dependency inspection, revision refresh, and transactional reimport.
- Native-owned portable single-material objects can explicitly create a separate Neutral Thin Glass material, with editable index and coverage, material history across the two definitions, and native saved-scene/legacy-project reopen. The smooth neutral environment-reflection scope is documented in [Realism](realism.md); broader production glass remains open.
- Public native `.material` APIs save, load, and transactionally reload validated manager-owned definitions. Version 2 covers non-terrain materials; version 3 preserves enabled four-layer terrain definitions and durable, reloadable per-layer texture descriptors. Terrain region weights remain separately owned. External projects exercise the same material API and scene-binding path.
- Caller-owned RGBA8 frame streams retain two single-level GPU allocations and publish complete frames through a stable texture handle. Exact byte admission, content revisions, and restored OpenGL unpack state preserve the previous frame on upload failure. A separate confined single-stream MJPEG AVI reader validates RIFF structure and frame count, retains a bounded reusable compressed-frame buffer and decodes one frame at a time through the existing image decoder. A deterministic video-only player supports pause, seek, repeat, and explicit integer-microsecond media time, using stable native texture updates only when the selected frame changes. OpenDML, embedded audio/multiple streams and other video codecs remain unsupported.

### Not yet available

- Text-entry import
- Drag/drop
- Dependency-graph tooling
- A complete editor-facing material-library workflow

See [model-loading.md](model-loading.md) for import limits and failure behavior.

## Scene / Camera

### Available

- Scene entities and logical selection ownership
- Cameras and input actions
- Screen rays and framing
- Transform actions
- Shared overlay gizmos
- Perspective 3D, Side 2.5D, Top-down 2.5D, and Isometric 2.5D presets
- Orthographic zoom and deterministic vertical-view bases
- Time-scaled normalized directional camera look; standalone and controller
  Play support keyboard arrow look alongside the existing mouse path.
  Standalone Play also supports the keyboard binding of the existing
  relative mouse-capture toggle. The native Linux player and rendered route
  fixtures verify camera movement, capture release before modal/route input,
  denied-route capture retention, and two-stage Escape. Exact Windows and
  physical-device acceptance remain open on the successor.
- Runtime camera follow from a live generation-checked scene entity, with
  target-local offsets, immediate updates, bounded positional smoothing, and
  atomic stale-target rejection

The Scene View Compass is a dynamic, camera-driven viewport instrument with axis snapping, orbit dragging, projection switching, persisted placement and scale preferences, and an application-local automation input path for deterministic graphical validation.

### Remaining hardening

The scene/camera feature boundary is functionally present, but collision-aware
camera motion, first-person and third-person rigs, camera blending, shake, and
broader visual/manual presentation validation remain open.

## Editor Workspace

### Available

The native Sandbox workspace includes:

- Scene View and utility panels;
- docked and detached production-panel surfaces;
- validated split topology;
- tabs;
- layout presets and named layout slots;
- layout history and reset-layout recovery;
- scrollable panel bodies;
- focus-loss/Escape cancellation.

Scene Objects exposes logical scene owners while retaining render-child identities for materials and component editing.

Available object operations include:

- Add Cube
- Duplicate
- Delete
- Make Editable
- visibility
- locks
- transforms
- World Transform Inspector for registered scene objects: numeric XYZ
  position, XYZ Euler rotation in degrees, and XYZ scale fields with pending
  edits, Apply, and Revert;
- bounded material inspection

UI controls use bounded IDs, matched frame construction, release-confirm behavior, and transactional composite drawing.

### Remaining work

- Complete project serialization
- Native desktop feel
- Complete manual interaction QA

See [ui.md](ui.md), [editor-controls.md](editor-controls.md), and [help/sandbox3d.md](help/sandbox3d.md).

## Game Authoring Foundation

> **Status:** Foundation

The Sandbox has a bounded Game Authoring V1 path for its registered scene objects.

### Scene identity and authored data

- Persistent Scene Document IDs map to generation-checked runtime entities through a dedicated adapter.
- Runtime handles are not serialized.
- The Scene Objects panel edits the persistent scene-level name through Game
  Authoring history. HSCN v1-v16 files use the legacy `Untitled Scene` default;
  HSCN v1-v17 files default to disabled clouds and zero aerial extinction.
  HSCN v1-v18 files default to a fully illuminated Moon. HSCN v1-v19 files default to no authored sprite. HSCN v1-v37 files have no authored HWTK weather binding. The reader accepts HSCN v1-v38, applying versioned defaults for fields absent from older files. Saves use HSCN v38 for a bound HWTK initial weather sample, otherwise v37 with native material-metadata triangle colliders, otherwise v36 with authored spotlight upper cutoff, otherwise v35 with native-source triangle colliders, otherwise v34 with custom texture descriptors, otherwise v33 with authored hinged-door configuration, otherwise v32 only with explicit authored oriented-box configuration (including disabled colliders), otherwise v31 with parent-use proxy identities, v30 with nonzero authored precipitation, v29 with an extended local-light collection, or v28.
- New Scene creates an empty, camera-ready Scene Document without a saved
  project-relative path. Save As creates its initial `.hscene` file; ordinary
  Save and Reload require an active saved path.
- Authored renderer enablement is persisted and applied as a separate runtime state from scene visibility; disabling it leaves the entity's visibility state intact while excluding it from the renderer passes.
- Object Details exposes authored Physics and Interaction values for bound objects.
- Supported values include primitive body/shape and trigger choices, eligible static native-source triangle colliders, interaction enablement, and prompt inspection. A decorative noninteractive child may explicitly bind its current direct parent through Parent Use; the pinned stable identity is not changed by reparenting and legacy children still block normally.
- Edits validate before the working scene is updated.

### Optional native billiards practice

A routed project can opt a scene into a single native billiards practice table.
The manifest binds one existing interactive table, its static cloth collider,
16 dynamic sphere bodies, and six static pocket liners by stable document ID
(see [scene authoring architecture](scene-authoring-architecture.md)).
Use **F** while the table is in reach, **Left/Right** to aim, **Up/Down**
to change power, **Enter** to shoot, **R** to respot a scratched cue ball,
**G** to start a new rack, and **Esc** to leave the table without exiting Play.
The existing physics world owns motion and contacts; no second minigame
simulation is used. The displayed aim line indicates direction, not a
collision prediction. Scene-local progression checkpoints preserve the round
when the project uses the existing progress mechanism. This is practice scoring,
not a complete competitive eight-ball ruleset or a general-purpose minigame editor.

### Optional native air hockey practice

A routed scene may declare one interactive surface, three round moving pieces,
six static rails and two goal sensors. The existing 2D physics solver owns the
puck, paddle contacts and swept goal events on the horizontal table. Use **F**
to enter in reach, **Arrow keys** to move the blue paddle, **G** to reset the
round, and **Esc** to leave without exiting Play. The red paddle follows a
bounded deterministic opponent. A separate modal camera renders the actual
native objects. Scene-local progress preserves both scores and all three
physical poses and velocities; closing the table freezes the round. This is
local practice, not networked or tournament play.

### Optional native foosball practice

A routed scene may declare one authored playing field, a ball, six rail
pieces, two goal sensors, eight shafts, eight handles and 22 figures. The
shared 3D physics solver moves linked objects through measured rod stops,
detects physical strikes and counts a goal only on an outward crossing
that fits the full ball through the authored goal mouth and meets a real
goal trigger. **F** opens the table in reach, **Enter** serves,
**Tab** cycles rods, **Left/Right** slides the selected rod, **Up/Down**
rotates it, **G** resets the round, and **Esc** leaves the table. Both sides
are controllable in practice; no competitive AI, multiplayer or tournament
rules are implied. An obstructed rigid drive yields only when the native
transaction can advance with motors stopped. Scene-local progress stores
the physical ball state, rod positions and angles, both goal counts and
whether the ball is awaiting a serve. The authored scene stays unchanged.

### Save and reload

Save, Save As, Reload, and Open Scene use the confined, checksummed `.hscene` format. Save As creates a new project-relative scene file without overwriting an existing scene and updates the `henka.project` startup-scene selection. The scene and manifest are committed transactionally; a manifest commit failure rolls back the scene write and leaves the active authoring path unchanged. The Open Scene form also provides **Startup** to choose the project startup scene independently of the active document. It validates the selected project-relative scene and stages a project-settings change; the live scene and saved file remain unchanged. The startup selection participates in Save/Discard/Cancel: Save commits it through the project-save transaction, Discard restores the saved selection, and Cancel retains the draft. Open Scene loads an explicitly chosen project-relative scene without changing the startup-scene selection. It validates an isolated candidate before replacing the active document; a cancelled or failed load retains the current scene and authoring state. The filesystem rollback path reports the recovery location if rollback itself cannot complete.

**Move Scene** relocates a saved scene to an unused project-relative path. If
the moved scene is the configured startup scene, its manifest entry changes as
part of the same transaction. Moving the active scene updates its authoring
path without discarding unsaved in-memory edits. If manifest replacement fails,
the scene file is moved back and the active path and authoring state remain
unchanged; a later retry can complete after the failure is removed.

**Duplicate Scene** copies a selected saved `.hscene` to a new project-relative
path. It never replaces an existing destination and does not change the active
scene, project startup-scene selection, or current authoring state. When the
active scene has unsaved edits, the copy contains the last saved file and those
in-memory edits remain only in the active scene.

**Delete Scene** removes one selected saved `.hscene` after explicit
confirmation. The active scene and configured startup scene are protected; to
delete either, first open another scene or choose and save another startup
scene. Cancel preserves the file and current authoring state. Confirmed
deletion is permanent and is not undoable.

The Open Scene form also lists project-relative `.hscene` files in a bounded,
deterministically sorted catalog with refresh and page navigation. Typing in
the path field filters the catalog; selecting an entry fills the field, and
clearing it restores the full catalog. If the catalog cannot be read, a
project-relative `.hscene` path can still be entered manually.

Project Open uses the startup-scene path in `henka.project`; Open Scene loads
an explicitly chosen document without changing that selection; Reload reloads
the currently active saved document. New, Open, and Reload transition
immediately when the authored scene, Terrain, and startup-scene setting are
clean. When any is dirty, the editor offers Save, Discard, or Cancel. Cancel
retains the active document and pending settings; Discard proceeds without
saving them, and Save proceeds only after all applicable saves succeed. An invalid dirty-state query blocks the transition
instead of assuming the document is clean. A dirty window-close request uses
the same choices. When closing from Play, choosing Save stops the Play session
before saving; ordinary scene authoring and Save/Reload mutations remain
unavailable while Play is active.

Candidate loads, rebinding, and runtime presentation updates fail closed and retain the prior authoring state on failure.

Project Open reads the confined `henka.project` startup-scene selection into a
fresh runtime scene and authoring coordinator, binds newly created runtime
entities to the persisted Scene Document IDs, and applies authored object,
hierarchy, and camera state only after the candidate validates. This supports a
close/reopen/edit/save/reopen cycle without reusing the prior runtime scene.
When opened with the asset manager, persisted mesh sources with confined OBJ,
glTF, or GLB paths are materialized as manager-owned runtime meshes. Other
persisted source kinds remain unsupported by this project-open entry point and
fail closed rather than being silently replaced.
When opened with the owning engine, persisted BOX, SPHERE, and PLANE primitive
sources are rebuilt through the bounded native authoring constructors and
retained as coordinator-owned runtime meshes. BOX uses X/Y/Z dimensions,
SPHERE requires equal X/Y/Z values and uses that value as its radius, and
PLANE uses X/Z as width/depth. Persisted authoring-mesh sources are resolved
beneath the project root, loaded through the versioned HAMS
reader, converted through the runtime mesh bridge, and retained with the same
coordinator ownership. The returned coordinator must remain alive while the
reopened scene uses those generated meshes, and the engine's renderer must
remain alive until the coordinator releases them. Unsupported or unresolvable
sources fail closed.

### Play lifecycle

Play, Pause, Resume, Step, and Stop are owned by a dedicated bounded session.

The Game Authoring path:

1. creates an independent runtime scene clone;
2. borrows renderer resources;
3. preserves generation-checked entity handles;
4. keeps runtime bodies and simulation transforms outside persistence;
5. destroys the runtime scene on Stop;
6. leaves the authored scene unchanged;
7. rejects authoring changes and scene save/reload while Play is active.

Play uses a bounded clone of the Edit baseline, so runtime state cannot leak back into authoring on Stop. Save Play State and Load Play State are explicit operations.

### Saved skeletal slots in Play

For a saved native mesh with a current skin binding, start Play and use the object's **Play saved clip** control or its authored startup clip. To blend, select the destination saved slot (one based), choose the runtime mode, enter a positive duration in **Runtime fade ms** and press **Fade to saved slot**. The destination starts at zero. Step advances the fade while paused. A completed Once clip can fade out from its final pose. Override gait with clip explicitly replaces controller animation until the next Play. Manual fades become available after replacement.

The MCP scene summary reports the zero based destination slot, destination phase, elapsed time and duration under `native_play_clip.fade` during a transition. Each activated actor keeps the validated clip set from activation until replacement or Stop. The displayed slot changes when the destination pose commits. Empty slots and overlapping fades are rejected. This operation does not edit keys or create an undo entry. Automatic locomotion requires a saved gait profile. Live cursor persistence, profile editing and foot locking remain open. The Animation Clip panel's Contact Intent section can explicitly add, read or remove per-effector half-open phase intervals with an ancestral chain root, effector-local sole point and weight. Contact intent is stored with the exact clip rig in standalone HCL3 (only when authored) and native project clip slots; non-contact clips retain the previous encoding. This is metadata, not automatic stance inference, IK support locking or physical contact acceptance.

### Routed project guards and in-world media

- Project-state route guards may require additional explicit same-requester Boolean grants via `runtime_route.<route>.condition_all.<local-key>=true`. All must be present and true in addition to the primary typed condition; undeclared, duplicate/aliased, wrong-type or automatic-once keys are rejected. Both live and staged destination admission recheck the whole gate without changing project state, enabling required packing items without treating optional items as blockers.
- Optional project-state route commitments use `runtime_route.<route>.cutoff.<target-local-key>=<required-local-key>`. The host records a hidden, immutable Boolean at successful route publication: true means the named clue was missing or false; false means it was present and true. Both keys identify explicit Boolean grants of the source route requester; the cutoff target must be read-only throughout the project, cannot alias other commitment targets, clue inputs, host clock/door/dialogue-once state, or HUD fields. A missing clue never denies the route itself. Separate routes may declare independent cutoff targets; rejected destinations and denied routes never publish these records. No declarations imply unchanged behavior. The engine does not assign story endings itself.
- Standalone routed project Play can bind a visible inline UV0 screen to an explicitly confined local video using `runtime_scene.<scene>.screen.<document-id>.video`, optional `.audio` (separate duration-matched local stream) and `.loop=true|false` (default true). The ordinary accessible F interaction toggles power; audio-backed displays follow the native mixer source-frame clock, silent displays follow elapsed Play time, and a power-off restores the original material. Power resets on scene departure/restart. No browser, remote media, autoplay, online account, general codec compatibility or audible-device synchronization is implied.

See [project scene routes](project-scene-routes.md) and [project-scoped progress](project-scoped-progress.md) for their runtime contracts.

### Scripting and behavior integration already available

The shared scripting foundation includes:

- a scripting API/host schema;
- bounded HenkaScript lexer/parser/type checking;
- bounded HenkaScript callable bytecode/VM execution;
- bounded Lua lifecycle execution;
- fixed-update/destruction and targeted contact lifecycle adapters;
- a language-neutral generation-checked behavior lifecycle runtime;
- a typed, bounded Script Host dispatcher;
- a FIFO event queue;
- isolated Play mapping from persistent object IDs to runtime entities for the current Entity, Transform, Physics, Audio, and Events slice;
- a bounded behavior-state store with explicit sidecar save/load;
- mixed-language `OnEvent` routing.

Persisted `.lua` and `.hks` attachments can be loaded through a bounded, confined-path asset loader and assembled into a mixed-language behavior runtime by persistent Scene Document object identity.

The Sandbox Play session owns that runtime for isolated Create/Start/Update/OnEvent/Stop dispatch.

### Inspector and source authoring already available

The Inspector can:

- create confined Lua or HenkaScript behavior templates;
- attach them transactionally;
- expose a bounded editable source panel;
- derive HenkaScript spans, colors, and insertion indentation from compiler tokenization/token APIs rather than an editor-owned grammar table;
- validate Lua through its backend while preserving persisted source formatting;
- preserve bounded source bytes, indentation, diagnostics, Save, and Revert behavior.

The source panel exposes **Edit**, **Save**, **Revert**, and **Reload**.

The Play-session seam can transactionally reload a persisted behavior backend while preserving the generation-checked slot and active lifecycle state. Reload uses the same coordinator seam in Play and reloads persisted source outside Play. Candidate reload failures preserve bounded source diagnostics through the editor seam.

### Incomplete

This is not a complete game editor. Remaining gaps include:

- broader imported-object registration;
- complete source/material/project serialization;
- production gameplay workflows;
- complete host API coverage;
- full Inspector authoring;
- debugger tooling;
- broader runtime/resource mapping;
- complete project scripting workflows.

See [scripting-foundation.md](scripting-foundation.md) for the scripting boundary.

### Runtime hierarchy foundation

The public runtime scene now provides a bounded generation-checked parent/child
transform foundation with cycle rejection, keep-local/keep-world reparenting,
deterministic direct-child enumeration, subtree propagation, and parent-
destruction promotion. Passing `HENKA_INVALID_ENTITY` enumerates root entities.
HSCN v38 associates a verified project-relative HWTK initial sample with a scene; HSCN v37 admits the native material-metadata triangle collider combination. HSCN v36 admits optional spotlight upper cutoff. HSCN v35 admits static native-source triangle colliders. HSCN v34 persists custom texture descriptors on material instance overrides. HSCN v33 persists opt-in hinged-door motion configuration and explicit oriented-box colliders alongside v31 decorative interaction proxy parent identities, v30 authored initial rain, snow, wind, periodic offsets and storm phase, the v29 sparse extended local-light collection and lunar phase, cloud and aerial perspective values alongside the scene-level name, parent IDs, an optional authored scene
camera, the value-owned
Character Controller component, pointer-free inline renderer material state,
supported non-terrain material-instance texture overrides by confined source
path, value-owned scene environment settings, direct lighting, fog, local-light
descriptors, reflection-probe volume descriptors, and prefab-instance provenance
for prefab-backed objects. That provenance includes the project-relative prefab
path, instance-root ID, durable source ID, and source revision. It also stores
an explicit non-root prefab local-transform override when one is authored.
v1-v14 documents migrate objects to roots in memory without rewriting the source file;
v7 data defaults the new controller component to disabled, v8 data retains its
controller payload while using defaults for the v9 renderer fields, and v10
data retains its environment while using default direct-lighting, fog, and
local-light/probe settings. v11 data retains direct-lighting and fog settings
while using default local-light/probe settings. Legacy documents without an
authored environment retain the runtime default; borrowed HDR textures and
renderer-owned captured GPU resources are not serialized.
The Sandbox Scene Document bridge applies persisted hierarchy and synchronizes
runtime reparenting back to bound document IDs; unbound runtime parents are
rejected without changing authored hierarchy state. The Game Authoring
coordinator owns bounded authored-object transaction history for hierarchy
reparent/unparent operations and other supported Scene Document object updates,
restoring both the authored object and its live runtime state through the
transactional bridge. Native mesh, material, terrain, and workspace histories
remain separate subsystem owners.
Broader imported object registration, complete source/material/project
serialization, cross-subsystem/project history, and production gameplay
workflows remain open. The public
Action API can author a parent or unparent operation through this runtime
foundation with explicit keep-local or keep-world behavior; rejected helper,
stale, locked, invalid, or cycle-producing relationships leave the hierarchy
unchanged.
The public Action API can also duplicate a live user-object subtree through
the bounded prefab snapshot path, producing new scene identities while
preserving captured hierarchy and object state; dry-run validation does not
mutate the scene. Broader hierarchy organization and cross-subsystem history
remain open.

## Prefabs / Reusable Scene Objects

- A bounded runtime prefab foundation is available through the public API.
  `henka_prefab_create_from_scene` captures a selected scene root and its active
  descendants in deterministic scene order; `henka_prefab_instantiate` creates
  independent production scene entities, preserves local transforms and
  hierarchy, and applies names, tags, visibility, renderer enablement, flags,
  bounds, interaction, and material state through the normal scene APIs.
- Explicit decorative interaction proxies are remapped to the corresponding
  instance parent on capture, placement, duplication and refresh, including
  source reparenting that leaves the member identities unchanged. Capturing a
  proxy without its pinned parent fails without producing a partial prefab.
  Assets requiring delegation use prefab format version 2; ordinary assets
  retain version 1 and both versions can be read. Parent chains must reach
  the declared root before dependency resolution.
- `henka_prefab_instantiate_under_parent` composes the captured root beneath a
  live scene entity using a caller-supplied local transform. Stale or invalid
  parent handles fail before allocation, and later hierarchy failures roll back
  the created instance.
- Logical selection ownership inside the captured subtree is remapped to the
  corresponding new identities. An owner outside the snapshot is not retained
  as a cross-instance reference; the new entity keeps its self-owned default.
- `henka_prefab_find_source_index` plus the mapped root and under-parent
  instantiation APIs expose a bounded deterministic source-to-instance mapping.
  Queries clear their output and fail closed when a mapped entity is stale or
  destroyed; destroying the mapping handle does not destroy scene entities.
  `henka_prefab_instance_destroy_entities` provides an explicit transactional
  teardown path for all currently live mapped entities, while retaining the
  handle with stale entries for idempotent cleanup.
- A live instance can apply, clear, and query a bounded local-transform
  override by source-local ID. The override is stored on the instance handle,
  leaves the reusable prefab snapshot unchanged, uses the scene's canonical
  transform representation, and clears as an idempotent return to the
  instance's captured baseline.
- Each captured source object also has a distinct source-local ID. Surviving
  source objects retain that ID across an in-memory refresh, newly captured
  objects receive monotonically increasing IDs, and saved prefab assets retain
  those IDs as their durable entry identities.
- `henka_prefab_instance_get_entity_for_source_id` resolves a live instance
  entity from its captured source-local ID. The lookup is independent of source
  ordering and rejects destroyed or unknown mappings instead of returning stale
  entity state.
- `henka_prefab_get_revision` and `henka_prefab_refresh_from_scene` provide
  bounded in-memory snapshot refresh. A successful refresh rebuilds the
  snapshot transactionally from a live source root and increments its revision;
  each newly created instance records the revision it captured. A rejected
  refresh leaves the previous snapshot and revision unchanged.
- `henka_prefab_instance_refresh` reapplies the supported inline presentation
  values, tags, entity flags, local bounds, logical selection ownership,
  borrowed source mesh pointers, and non-overridden borrowed material asset
  state to a live mapped instance when
  source membership and source-local IDs are unchanged. It adopts current
  canonical local transforms edited through the general scene API before
  applying the source: root placement remains instance state, and a changed
  non-root transform becomes an instance override. It preserves those
  overrides, updates their source baselines, rejects stale mappings or
  membership changes before mutation, and is idempotent for an already-applied
  revision. A persisted asset-backed material override fails closed when a
  source refresh would conflict with its unsupported override payload rather
  than becoming an inline override. Mesh, presentation, and material-asset
  changes use one preflighted scene transaction, so capacity or allocation
  failure leaves the live instance and its refresh bookkeeping unchanged.
- `henka_prefab_set_asset_path` and `henka_prefab_save_file` provide a
  project-relative `.hprefab` identity and confined, atomic persistence for
  captured source IDs, revisions, hierarchy, transforms, presentation values,
  interaction state, bounds, and supported material state. Inline material
  scalars are persisted when they have no borrowed texture dependencies;
  manager-owned mesh and material assets are represented by their canonical
  source paths.
- `henka_prefab_load_file` reconstructs an independent prefab candidate through
  the supplied asset manager and runtime shader authority. Malformed, future-
  version, path-confined, or unresolved-dependency inputs fail closed without
  publishing a partial output. `henka_assets_reload_prefab_asset` adopts a
  successfully loaded candidate into the existing manager-owned prefab pointer,
  preserving source-local IDs and allowing already mapped instances to refresh
  from the new snapshot. A failed reload leaves the prior prefab and metadata
  unchanged. Saving a bound authoring scene synchronizes supported runtime
  presentation values, including prefab-instance transforms, into the Scene
  Document candidate; reload restores those values transactionally. Persisted
  prefab assets do not yet serialize explicit per-instance material override
  payloads. Non-overridden borrowed material assets refresh through their
  owning asset authority; persisted asset-backed overrides fail closed rather
  than being flattened into inline material state.
- HSCN v20 retains prefab-instance provenance and explicit non-root local
  transform override metadata for a prefab-backed object group:
  the project-relative prefab path, instance-root ID, durable source ID, and
  source revision. The document validator rejects missing or mismatched
  provenance, duplicate source IDs within an instance, prefab fields on
  non-prefab sources, invalid override transforms, and overrides on a prefab
  root. Loading v1-v14 documents initializes provenance and override fields to
  their defaults in memory; v15 documents retain provenance and initialize the
  new override fields to their defaults. Legacy files are not rewritten.
- The Sandbox3D asset-backed project-open path materializes each persisted
  prefab group through the supplied asset-manager authority, the normal Scene
  Document, and the runtime scene. It resolves the saved prefab path and
  revision, reuses the manager-owned prefab for repeated instances, maps each
  durable source ID to the corresponding live entity, and rejects incomplete
  or mismatched groups before publishing a partial authoring scene. The asset
  manager must outlive the returned authoring coordinator and its instances.
- When an ordinary Sandbox clone source already has a Game Authoring binding,
  the newly-created duplicate is registered with the same Scene Document and
  receives a distinct authored identity for later save and reload. Sources
  outside that binding boundary remain live editor objects. Cloning a
  prefab-instance member is rejected until explicit instance-duplication
  semantics exist; its prefab provenance is not silently flattened into an
  ordinary object.
- The bound-object Authoring panel exposes a confined Create Prefab action.
  It captures the selected ordinary scene root through the production prefab
  authority and saves `prefabs/object_<document-id>.hprefab` without mutating
  the live Scene Document. Prefab-derived members are rejected until explicit
  instance-duplication semantics exist.
- The Sandbox manager asset browser exposes persisted Prefabs separately from
  textures, materials, and meshes. Selecting a manager-owned prefab resolves it
  through the asset authority; Place Prefab creates a real mapped authoring
  instance at the origin and records its prefab path, revision, durable source
  IDs, and Scene Document provenance. The Game Authoring coordinator also places
  a mapped instance under a bound ordinary parent using a local root transform;
  prefab-derived parents are rejected, and the Asset Browser exposes this as
  Place Under Selected. Placement remains the bounded placement authority;
  supported durable instance overrides, Apply/Revert, Unpack, and grouped
  Delete are owned by Game Authoring.
- The Asset Browser also exposes `Update From Selected` for a selected
  manager-owned Prefab. It rebuilds the persisted asset from one ordinary
  authored source object, preserves durable source-local IDs when the captured
  membership and hierarchy remain compatible, and refreshes every tracked
  mapped instance to the new revision. Prefab members, ambiguous persisted
  identity, and source membership or hierarchy changes fail closed; deep nested
  composition remains outside this bounded editor workflow.
- Ordinary Sandbox Delete recognizes a mapped prefab member and routes through
  coordinator-owned group teardown. The complete mapped instance is removed,
  the manager-owned prefab asset and other instances remain available, and a
  stale member is rejected without being treated as an ordinary scene object.
- Reloading that project validates the persisted prefab source path, revision,
  membership, and durable source IDs against the already materialized live
  instance, then reapplies the document-authored transform and hierarchy
  through the prepared scene swap. A changed or stale prefab source fails
  closed while preserving the previous live scene and authored document.
- Snapshot text is owned by the prefab. Meshes, shaders, textures, and material
  definitions remain borrowed from their existing owners and must outlive the
  prefab and its instances. Instantiation is bounded to 4096 entries and rolls
  back all newly created entities if validation or allocation fails.
- Runtime structural source-membership reconciliation, explicit mapped-instance
  duplication, mapping detach, and manager-owned asset-backed instance material
  overrides are implemented at the core Prefab layer. Game Authoring save/load
  directly proves asset-backed material override persistence, and bounded
  manager-owned unpack preserves persistent document IDs, hierarchy, current
  supported authored state, and reconstructible manager-backed mesh identity.
  Game Authoring now also exposes explicit Apply Instance Edits and Revert to
  Prefab operations for supported non-root local-transform and manager-owned
  asset-backed material overrides. Apply records current live edits as
  instance-owned Scene Document state without rewriting the reusable `.hprefab`
  source; Revert restores the current source values. Both operations participate
  in the existing Game Authoring undo/redo stack, and replay reconciles the
  live Prefab mapping rather than creating a second history authority.
  Editor-native Create/Place/Update From Selected plus selected-instance Apply,
  Revert, Unpack, and Delete controls now reach the existing Prefab/Game
  Authoring authorities.
  The packaged Sandbox now also exercises the Game Authoring source-capture,
  mapped-instance refresh, save/load, and Play-restart path. The packaged
  Sandbox and external game template exercise the public Prefab
  save/load/instantiate/override/duplicate/detach workflow. Within the
  declared bounded 3D Prefab scope, the runtime, editor, persistence,
  package, and external-consumer paths form the available workflow. Nested
  Prefab composition and cross-project asset relocation remain future
  expansion.

## Modeling / Content Authoring

> **Status:** Available within the bounded foundational Modeling scope.

### Integrated workflow

- Object, Vertex, Edge, and Face workflows are integrated into the Sandbox.
- Component selection, connected selection, bounded edge-loop selection, normal/X-Ray box selection, one-ring soft movement, axis-constrained movement, visible authored-face surfaces, and topology feedback are available.
- Box selection uses authored component identities and does not expose renderer triangulation as topology.
- Edge-mode includes a transactional face-backed boundary/interior split for
  one or a bounded pairwise-disjoint batch of edges, with Preview, Apply,
  Cancel, and replacement-edge selection.
- Edge-mode also includes a bounded compatible interior-triangle edge flip
  that replaces one diagonal with the opposite diagonal through candidate-first
  Preview, Cancel, Apply, and replacement-edge selection, with Undo/Redo on the
  direct-object and shared operator routes.

### Authoring mesh contract

The authoring mesh API provides:

- stable vertex/edge/face identities;
- connectivity and boundary queries;
- material regions;
- per-mesh material slots bound to authored regions, rendered as material-specific draw sections and persisted in HAMS v8;
- per-corner UV metadata;
- smoothing and hard-edge intent;
- fail-closed polygon validation;
- deterministic caller-owned triangulation;
- transactional batch deletion of selected faces while preserving at least one
  renderable face;
- bounded shared undo/redo.

### Topology analysis and safe repair

Topology analysis produces a deterministic non-destructive report covering:

- component structure;
- boundaries;
- manifold state;
- winding;
- seams;
- hard edges;
- degeneracy;
- duplicate faces;
- coincident vertices;
- valence;
- face-shape metrics.

Explicit repair can transactionally remove only enabled safe issues:

- isolated vertices;
- exact duplicate faces with matching winding, UVs, material, and smoothing;
- degenerate faces.

Unsafe duplicate groups are rejected. Vertex welding and winding rewrites are not implicit repairs.

### Vertex operations

Published Vertex operations include:

- Merge Center
- Merge Active
- Merge by Distance
- Connect Vertices, including the bounded two-vertex Preview/Cancel/Apply
  operator path for non-adjacent corners on one face
- Smooth Vertices / Relax through the bounded Preview/Cancel/Apply operator;
  selected vertices move toward the simultaneous average of their topological
  neighbors with factor `[0,1]`, while topology, stable component identities,
  per-corner UVs, material regions, and smoothing metadata remain unchanged
- Dissolve Vertex
- Delete Vertex
- bounded Rip Face(s) for one or more pairwise-compatible selected surface
  vertices and each vertex's lowest logical-ID incident face; all new
  duplicates are selected through the transactional Preview/Cancel/Apply and
  undo/redo path
- Vertex Bevel
- bounded Vertex Extrude for a connected open boundary vertex fan, including the one-face corner case
- bounded compatible closed interior vertex-fan offset/cap replacement with per-face material and smoothing preservation; the original selected vertex remains a valid loose vertex
- bounded batch Vertex Extrude for pairwise fan-disjoint boundary vertices
- bounded batch Vertex Extrude for pairwise fan-disjoint or connected compatible closed interior fans
- bounded contiguous same-face boundary-vertex-chain extrusion, including a full
  face boundary, routed through the transactional boundary-edge-chain operation

Bounded open-fan Vertex Extrude preserves the base vertex, creates one offset cap vertex, replaces the incident fan, and creates the two boundary side faces transactionally.
For a compatible closed interior fan, it replaces the incident fan with an offset cap, preserves each source face's material and smoothing state, and preserves the original selected vertex as a valid loose vertex; it does not publish a non-manifold single-vertex side wall.
The closed-fan batch form applies that same operation to selected vertices on
pairwise disjoint or connected compatible face neighborhoods in one
candidate-first transaction. The original selected vertices remain valid loose
vertices. Mixed loose and surface selections, duplicate selections, and
unsupported mixed or non-manifold neighborhoods fail closed.

The connected boundary-chain form accepts a selected open or closed run of
boundary vertices on one face and publishes the corresponding edge-chain
extrusion transactionally. It does not broaden support to interior or branching
vertex selections.

The shared modeling-operator session also previews and applies Connect Vertices
for exactly two non-adjacent vertices on one compatible face. Cancel leaves the
committed source unchanged, and Apply uses the existing authoring undo/redo
history boundary. The selected-face triangulation control uses the same
transactional operator route, including candidate preview, cancel, apply, and
undo/redo preservation. It accepts one or a bounded vertex-disjoint planar
face selection; shared-vertex selections fail during Preview and leave the live
mesh unchanged.

Disconnected, loose-edge, and incompatible-normal fans fail closed. Closed
interior fans retain mixed material and smoothing metadata on their replacement
faces.

Smooth Vertices / Relax is a bounded position-only operation. It evaluates all
 selected targets from the unchanged source before publishing one validated
 candidate, rejects duplicate or invalid selections and loose vertices without
 incident edges, and participates in the direct-object and shared operator
 undo/redo paths. It does not currently provide boundary constraints, corner
 pinning or curvature-preserving smoothing. The separate native sculpt brush workflow is described in [native authoring](authoring-mesh.md).

### General transactional operations

Available operations also include:

- plane/box creation;
- duplicate;
- face winding flip for one or a bounded unique face selection;
- bounded compatible interior-triangle edge flip;
- face-normal translation for one or a bounded vertex-disjoint face selection;
- face extrude;
- selected face-region extrusion with shared translated caps and transactional
  source-preserving behavior for isolated regions;
- bounded batch extrusion for pairwise-distinct loose vertex selections;
- bounded batch extrusion for pairwise fan-disjoint boundary vertex selections;
- bounded extrusion for contiguous same-face boundary-vertex chains;
- bounded disconnected or full-edge-connected face inset;
- bounded disconnected or full-edge-connected planar face bevel rings;
- bounded disconnected or full-edge-connected face subdivision, including conforming shared midpoints on incident unselected face loops when their corner capacities permit; split hard/seam edges and per-corner UVs retain their intent;
- deterministic planar face triangulation for one face or a bounded batch of
  unique planar faces, including faces that share an existing edge or meet at
  a vertex;
- transactional deletion of a bounded selected-face set while preserving one
  renderable face;
- transactional fill for one or more independent closed boundary loops;
- bounded single-quad face Loop Cut;
- bounded vertex-disjoint batch Loop Cut for isolated quad-face selections;
- bounded uniformly spaced multi-cut across compatible open quad strips and
  closed rings through the native authoring and Sandbox paths;
- planar UV projection;
- bounded single-face UV transforms;
- bounded UV-island scaling and packing from a selected seed face;
- deterministic bounded packing of all UV islands into the unit square;
- deterministic planar-chart unwrap for connected planar UV islands;
- deterministic cylindrical unwrap for bounded non-degenerate side surfaces
  around the selected X, Y, or Z axis, including generated wrap seams;
- deterministic spherical unwrap for bounded non-degenerate ellipsoidal or
  spherical surfaces around the selected X, Y, or Z axis, including centered
  pole UVs and generated longitude-wrap seams;
- seam detection;
- transactional Toggle UV Seam for selected Edge-mode components.

The integrated Sandbox panel routes bounded multi-cut and UV projection,
single-face transforms, selected-island scaling/packing, all-island packing,
and planar-chart unwrap through the modeling transaction path. Cylindrical
unwrap is available for bounded non-degenerate side surfaces and maps angular
and axial coordinates around the selected axis while marking the generated
wrap boundary as a seam. Spherical unwrap is available for bounded
non-degenerate ellipsoidal or spherical surfaces and maps normalized longitude
and latitude around the selected axis, using centered pole UVs and marking the
generated longitude boundary as a seam. All-island packing uses the selected
Face as its authoring context and lays out every seam-delimited island in a
deterministic padded grid while preserving each island's relative proportions.
Planar-chart unwrap projects each seam-delimited planar island on its dominant
geometric axis before packing it; degenerate or non-planar islands fail closed
without source mutation. The Edge-mode seam control also uses this path and
provides preview, Apply/Cancel, and undo/redo history.

The core authoring-mesh API also provides selected face-region extrusion. It
averages the selected face normals, omits internal walls between adjacent
selected faces, and preserves logical face, material, smoothing, UV, hard-edge,
and seam state. The mesh operation is clone-validated and fail-closed. The
shared Sandbox modeling session routes selected face regions through preview,
Apply/Cancel, and undo/redo using the same transaction boundary.

### HAMS persistence

HAMS v8 writes portable little-endian data through unique same-directory temporary files and reads v2-v7 compatibility sources.

HAMS v5 introduced persisted loose vertices and zero-face wire edges. HAMS v6
extends that record format with explicit UV seam state. HAMS v7 retains the v6
record layout and expands configured face-corner capacity beyond 32, up to the
hard vertex bound. HAMS v8 retains those fields and adds material slots and region-to-slot bindings. Legacy files are migrated in memory only and are not
silently rewritten.

Native authoring sources can also be exported as OBJ, binary little-endian PLY,
and binary STL. OBJ writes face-corner UVs and standalone wire edges as line
records. PLY retains indexed polygons, per-corner UVs, material region numbers,
smooth-face flags, and an edge table with hard/seam flags; external readers may
ignore optional properties. STL writes oriented triangles and facet normals
only, without units or material bindings, and rejects unsupported surfaces.
Each export publishes a completed temporary file atomically. The editor exposes
separate Export HAMS, Export OBJ, Export PLY, and Export STL actions; HAMS remains
the authoritative editable source. Binary export runtime tests cover output
structure and failure paths. PLY and STL are export-only in the current
asset-loading scope; native editable reload uses HAMS. Individual editor export
and independent reader acceptance remain outstanding. See [native authoring mesh](authoring-mesh.md#binary-geometry-export).

### Imported-object authoring

Imported nontrivial objects can take the Make Editable path.

The bounded native authoring workflow also includes:

- native source persistence;
- evaluated mesh replacement;
- material promotion;
- supported PBR overrides;
- procedural detail textures;
- material undo/redo.

### Edge authoring boundary

Available edge authoring includes:

- bounded edge-loop/ring selection;
- transactional single-edge dissolve and a bounded pairwise-disjoint batch
  dissolve for compatible interior edges;
- one face-backed edge delete of its incident face set, or a bounded
  pairwise-disjoint batch delete of face-backed edges with disjoint endpoints
  and incident faces;
- a bounded pairwise-disjoint batch delete of standalone wire edges that
  preserves their vertices;
- transactional split of one, a bounded pairwise-disjoint batch, a
  contiguous same-face boundary-edge chain, or a bounded batch of independent
  boundary-edge chains of face-backed boundary or interior edges at a factor in
  (0,1), with interpolated per-corner UVs and preserved hard/seam metadata
  through the Sandbox operator;
- bounded standalone boundary-edge bevel;
- bounded multi-edge boundary bevel across distinct faces;
- bounded same-face boundary bevel with shared-endpoint corner caps;
- bounded compatible interior-edge bevel for isolated two-quad patches,
  pairwise vertex-disjoint selections, and covered connected quad strips;
- one compatible three-edge branching interior fan around a valence-three
  vertex with a transactional center cap;
- transactional fill for one selected closed boundary edge loop;
- bounded bridge for two distinct compatible boundary edges, two disjoint
  equal-length compatible boundary-edge chains, or an even batch of
  independent compatible chain pairs through the shared Edge-mode
  Preview/Apply/Cancel transaction;
- bounded surface-connected extrusion for one open boundary edge, one
  contiguous boundary-edge chain, or a batch of independent boundary-edge
  chains, plus a pairwise vertex-disjoint batch on distinct faces;
- bounded single-sided extrusion for one compatible interior edge shared by
  two quads, with deterministic incident-face selection and transactional
  preview/apply routing;
- bounded pairwise-disjoint extrusion for compatible interior edges across
  independent two-quad patches, with one candidate-first commit;
- bounded connected interior-edge extrusion for a simple, pairwise
  vertex-disjoint path across compatible quad strips, with deterministic
  path ordering and transactional preview/apply routing;
- bounded batch extrusion for independent simple connected interior-edge
  paths across compatible quad strips, with one candidate-first commit;
- bounded compatible closed interior-edge-cycle extrusion when the complete
  cycle exactly bounds one source face, or when a connected degree-two cycle
  encloses a unique smaller connected face region, routed through the
  canonical face-extrusion transaction;
- one compatible complete closed interior edge fan around an interior vertex,
  routed as a canonical enclosed face-region extrusion with a translated cap
  and boundary side faces;
- transactional same-face extrusion for one contiguous boundary-edge chain or
  a bounded batch of independent boundary-edge chains.

Surface-connected boundary-edge extrusion offsets each selected edge along its
incident face normal, preserves the source face and selected hard-edge intent,
and creates one connecting quad per edge transactionally. Independent selected
components are partitioned into simple boundary chains and published together
through the same candidate-first transaction.

Compatible interior-edge extrusion selects the lower logical-ID incident quad,
offsets that quad along its face normal, creates one connecting quad, and leaves
the neighboring quad unchanged. Pairwise-disjoint selections apply those
independent transactions through one validated candidate. The connected path
form and the bounded independent path batch apply the same transactional step in
deterministic path order. The complete closed interior edge fan selects its
enclosed face region and reuses the canonical face-region transaction. Matching
material/smoothing metadata, continuous
per-edge UVs, and non-hard, non-seamed source edges are required for the
single-edge, simple-path, and closed-cycle forms; preview, cancel, apply, undo, and redo use
the existing authoring history boundary. A closed interior cycle must be
connected, have degree two at every selected boundary vertex, use compatible
two-face edges, and separate a unique smaller connected face region.

Other interior/manifold configurations, mixed-face chains, disconnected
components beyond independent compatible edges and simple paths, equal-sized,
non-separating, incomplete or otherwise ambiguous cyclic/fan domains, mixed
branching, shared-endpoint components, and otherwise unsupported batches remain rejected.
Face-backed split supports pairwise-disjoint boundary or
two-face interior batches, contiguous same-face boundary chains, and bounded
batches of independent boundary chains; broader branching and generalized
split workflows remain rejected.

Interior bevel rejects:

- hard edges;
- material/smooth/UV discontinuities;
- non-quad faces;
- neighboring shared boundaries;
- ambiguous endpoint fans.

Mixed interior/boundary bevel, branching bevel or extrusion domains beyond the
bounded three-edge fan, otherwise unsupported connected interior domains, and
broader edge topology operations remain outside the bounded foundational scope.

The shared Sandbox modeling session and Authoring panel expose the bounded
preview/cancel/apply path for face, boundary-edge, and compatible interior-edge
extrusion.

### Scope boundary and later work

The bounded foundational Modeling scope is complete for the production paths
listed above. The following capabilities remain outside the current supported
scope:

- broader non-manifold or incompatible-normal fan handling;
- broader topology tooling and generalized branching or batch split workflows;
- broader automatic UV unwrap beyond bounded planar, cylindrical,
  spherical/ellipsoidal, convex automatic atlas and harmonic disk charts;
- texture painting beyond the bounded UV Atlas Paint 64 pixel tile;
- complete production rigging, skinning and animation authoring beyond the
  [native character foundations](character-authoring.md#current-scope-and-reading-order),
  including current viewport authoring and saved rig/binding/clip gameplay paths;
- source export beyond HAMS, OBJ, binary PLY, and binary STL, and broader
  interchange guarantees beyond their documented representation limits;
- production-quality showcase anatomy/mechanical topology.

## Scripting / Behaviors

> **Status:** In Progress

### Available foundation

- Bounded HenkaScript and Lua lifecycle adapters
- Compiler-owned HenkaScript editor tokenization
- Scene Document binding
- Play dispatch
- State persistence
- Cross-language events

Broader runtime/resource mapping, complete Inspector authoring, and debugger tooling remain unfinished.

### Loose-component and wire/point authoring support

The core authoring representation preserves explicit loose vertices and standalone wire edges with stable logical IDs, bounded reusable storage, explicit UV seam metadata, and HAMS v8 save/reload support.

The core modeling API also provides:

- bounded explicit-direction loose-vertex extrusion for one or a
  pairwise-distinct batch that preserves each source vertex and creates one
  metadata-inheriting standalone wire edge per selected vertex transactionally;
- bounded loose-edge extrusion for one or a pairwise-disjoint batch that creates
  one parallel edge and one quad face per selected source edge transactionally;
- bounded standalone loose-edge midpoint splitting for one or a pairwise-
  disjoint batch, preserving endpoint UV/material data and hard/seam intent
  on every replacement edge;
- bounded standalone loose-edge deletion for one or a pairwise-disjoint batch,
  preserving the loose vertices and rejecting face-backed, duplicate, or
  shared-endpoint selections;

Both reject unsupported source topology and invalid direction/distance inputs.

The topology overlay presents all authored source vertices and distinguishes loose vertices, boundary edges, and manifold edges with deterministic high-contrast markers.

The shared Sandbox modeling-operator session and Authoring panel can preview,
cancel, and apply extrusion for one selected face, one or a bounded batch of
loose vertices, one or a bounded batch of compatible boundary vertices,
including a contiguous same-face boundary-vertex chain, or one standalone edge
through core transactional operations. The Edge-mode loose split control also
accepts one or a bounded pairwise-disjoint batch of standalone wire edges.
The same control routes one open boundary edge, a contiguous same-face
boundary-edge chain including a full face boundary, or a bounded pairwise
batch of selected open boundary edges through face-normal surface-connected
extrusion.

### Renderer-backed loose geometry

- Homogeneous wire-only and isolated-vertex-only authoring sources have bounded renderer-backed line and point evaluation.
- Mixed surface-plus-loose and no-face wire-plus-point sources use bounded renderer-backed multi-primitive ownership, preserving triangle, wire, and isolated-point parts instead of dropping or rejecting valid source geometry.
- Vertex-mode controls can add a loose vertex from finite X/Y/Z coordinates or add a standalone edge from exactly two selected vertices through the same transactional source/render/history boundary.

Broader loose-component editing and interior surface-connected Vertex Extrude
beyond compatible connected or fan-disjoint closed-fan regions remain
unavailable. The supported Edge Extrude boundary is
limited to compatible single edges, pairwise-disjoint edges, simple connected
paths and independent path batches, boundary chains, the uniquely enclosed
closed-cycle form, and the documented three-edge branching fan. Branching,
mixed, equal-sized, non-separating, and unsupported shared-endpoint domains
remain outside those bounded paths.

### Quad-strip traversal, Loop Cut, and Edge Slide

A bounded deterministic compatible quad-strip traversal foundation is available for modeling operators.

It:

- records ordered face/entry/exit edges;
- terminates at boundaries or reports a closed ring;
- rejects hard, material, smoothing, UV, non-quad, non-manifold, and ambiguous crossings without partial output.

The shared topology layer also orders connected selected edge chains and cycles deterministically for Edge Slide and future edge-set operators.

Available operations include:

- bounded single-quad face Loop Cut;
- one factor-controlled batch Loop Cut across a vertex-disjoint selection of
  isolated quad faces, with candidate-first failure behavior;
- one factor-controlled quad-strip Loop Cut across a compatible open strip or closed ring;
- uniformly spaced multi-cut across a compatible open quad strip or closed ring,
  with selected-face Sandbox Preview/Apply/Cancel and undo/redo routing;
- a bounded batch of uniformly spaced compatible quad strips, including
  vertex-connected strips and compatible strips that intersect through shared
  quad faces; canonical start-edge ordering makes the batch selection-order
  independent, and multi-face selection retains transactional
  Preview/Apply/Cancel plus undo/redo routing;
- bounded signed-factor Edge Slide for one or more pairwise vertex-disjoint
  compatible open edge-loops or closed edge-cycles selected in one transaction.

For Loop Cut, the editor validates a user-entered factor in the open interval `(0, 1)`, supports Preview/Refresh plus Apply and Cancel, and commits the candidate through the transactional engine boundary.

For Edge Slide, the shared modeling operator session supports preview, numeric
factors in `(-1, 1)`, cancel, and one transactional Apply for the complete
pairwise-disjoint selection while preserving topology.

Preview changes evaluated render state only. Authoritative source/history changes occur on Apply.

The bounded bridge operation connects two distinct compatible boundary edges
from different faces with one material- and smoothing-preserving quad, two
disjoint equal-length compatible boundary-edge chains with one quad per paired
edge, or a bounded even selection of independent compatible chain pairs. Each
pair may contain open chains or simple closed loops; pairing is deterministic
and preserves endpoint UV data through the same transactional
source/render/history boundary.

A selected closed boundary edge loop can also be filled with one deterministic
polygon through the same source/render/history transaction. Boundary-only,
simple, compatible loops are supported; open loops and incompatible metadata
 fail closed without source mutation. Branching bridge domains,
 general branching, consumed-seed, duplicate-traversal, or otherwise ambiguous
 loop-cut networks, and generalized split operations beyond the standalone
 loose-edge midpoint path remain incomplete.

See [authoring-mesh.md](authoring-mesh.md), [runtime-foundations.md](runtime-foundations.md), and [showcase-assets.md](showcase-assets.md).

## Terrain / World

### Available foundation

- Deterministic four-layer material contract
- Bounded region persistence
- Streaming observers
- Resident CPU/physics/render owners
- Height and paint edits
- Fixed-budget edit history
- Collision patches
- Neighbor-aware normals
- Bounded LOD transitions
- Transactional mesh replacement

The Sandbox exposes terrain brush interaction, material-layer inspection, save/reload, stream diagnostics, and Rendered presentation.

Headless and dedicated-server paths exercise authority, snapshot recovery, and restart persistence.

### Remaining work

Automated topology and all-edge correspondence checks exist. Four-way corner visual approval, broader-world streaming, and background regeneration remain unfinished.

See [terrain.md](terrain.md) for the authoritative terrain contract.

## Physics

### Available

Physics v1 provides a bounded rigid-body scope with fixed-step static, dynamic,
and kinematic bodies with:

- sphere colliders;
- upright capsule colliders;
- axis-aligned box colliders;
- plane colliders;
- bounded static heightfield colliders;
- bounded static triangle-mesh colliders for sphere, upright-capsule, and
  axis-aligned-box contacts plus raycasts;
- contacts;
- impulses;
- friction;
- restitution;
- trigger events;
- raycasts.

Pure vector normalization and physics/scene ray directions are scale invariant
for finite nonzero inputs, including very small representable directions.
Zero and nonfinite direction inputs remain invalid for ray queries. Explicit
geometry and light-authoring tolerances are checked before normalization.

Sandbox Physics QA and selected-body activation are available. The packaged
`--physics-smoke-test` path exercises six real scene-linked bodies through
static, dynamic, and kinematic modes, fixed-step motion, collision/trigger
events, raycast, and reset. Numeric, allocation, and body-replacement failures
preserve prior simulation state where the contract requires retry safety.

The runtime also exposes world-point impulse application with shape-specific
inertia and a transactional reset of explicitly selected, unjointed dynamic
bodies. Reset preserves unrelated body state and does not erase last
completed-tick contact observations until the next ordinary simulation step.

### Outside this declared scope

- Mesh/mesh collision
- Dynamic or kinematic triangle-mesh bodies
- Arbitrary concave Scene Document authoring
- Constraints
- Advanced simulation

## Character Controller

The public Character Controller foundation is available for a real dynamic
upright capsule body. It validates bounded planar input, supports optional
bounded acceleration and deceleration tuning, grounded jump queuing, rejects
stale physics bodies, supports explicit teleport/repositioning through the
physics transform contract, and participates in the caller-owned fixed-step
lifecycle. It projects planar movement away from blocking non-walkable contact
normals, preserving tangential motion for bounded wall sliding. Zero
acceleration or deceleration preserves the immediate response for that
direction. A teleport can preserve or clear the body's velocity as requested.
A zero capsule half-height is sphere-equivalent for compatibility. An optional
live scene/entity link uses the normal physics transform path to keep the
controller's scene representation synchronized after creation, teleport, and
successful fixed steps. Destroyed, stale, or replaced scene entities do not
receive controller writes.

Controller settings can also be authored as value-owned Scene Document data,
persisted through the current format, migrated from the previous format, and
consumed by the normal Play session. A transient Play-session configuration can
override the authored values without changing the document.

Full Character Controller movement remains unfinished: swept movement,
advanced slope traversal and surface response, advanced moving-platform
behavior, and step offsets are not currently implemented. Contact-aware planar
sliding against blocking contacts, basic traversal across supported walkable
planes, bounded kinematic-platform motion inheritance, configurable
slope-aware grounding classification, and the accepted ground normal are
available. Mesh collision, constraints, and advanced simulation also remain
open.

See [physics.md](physics.md) and [help/sandbox3d.md](help/sandbox3d.md).

## 2.5D

Current 2.5D foundations are camera presets, orthographic framing/zoom, stable vertical orientation, and Sandbox persistence.

## 2D

> **Status:** Foundation

Henka 2D remains at Foundation maturity. Its bounded runtime includes canonical XY transforms and camera helpers, scene-owned sprites and ordered rendering, sparse tile layers and tileset metadata, terrain variants, bounded cardinal tile navigation, fixed-tick animation graphs, swept planar controllers, and a separate convex rigid-body world with joints and checkpoints. HSCN v28 persists supported planar sprite, tile-layer, player, camera, lighting, particle, animation, and physics authoring data. Optional preview, workbench, and Play tools are separate from the standard editor. Integrated 2D authoring, full Game Authoring Play orchestration, general 2D/3D composition, and complete external-project/package acceptance remain open.


See [2D foundations](2d-foundation.md) and [animation assets](animation2d-asset.md).

## Networking / Dedicated Server

### Available foundation

- Renderer-free dedicated-server host
- `henka_runtime` consumer boundary
- Fixed-tick simulation
- Loopback connectivity
- Terrain authority
- Snapshot recovery
- Edit persistence
- Graceful shutdown
- Bounded relevance-filtered reconnect/late-join selection

### Remaining work

Authentication, broader residency orchestration, production-scale capacity, and multiplayer soak remain unfinished.

See [dedicated-server.md](dedicated-server.md) and [external-game-projects.md](external-game-projects.md).

## Persistence

### Available foundation

Settings and save slots use:

- confined paths;
- bounded identifiers;
- complete record validation;
- same-directory temporary files;
- flush/close-before-replace behavior;
- failure retention of prior in-memory state.

Authoring sources use HAMS v8. The Sandbox Game Authoring V1 workflow uses the bounded, checksummed HSCN v28/v29/v30/v31/v32/v33/v34/v35/v36/v37/v38 `.hscene` Scene Document for registered objects, supported components, hierarchy, environment, prefab provenance, bounded Lua/HenkaScript behavior attachments, and supported 2D authoring data. Readers accept v1-v38 and migrate missing fields in memory without rewriting the source file. HAG2, H2TM, H2PW, HWTK and HCLK are independent bounded assets or snapshots, not implicit Scene Document components. See the [persistence overview](persistence.md) for the format authorities.

### Not yet available

- Complete scene/project serializer
- Remote/network-backed save policy

See [persistence.md](persistence.md) and [authoring-mesh.md](authoring-mesh.md).

## External Project Support

### Available foundation

Real games are intended to live in separate repositories.

- The external game template consumes public authoring and Terrain boundaries without depending on Sandbox source.
- The external server template links only the renderer-independent runtime boundary.
- Windows validation covers configure/build/startup and bounded public-API consumer smokes.

### Remaining work

A complete external scene/project editor and serializer remains future work.

See [external-game-projects.md](external-game-projects.md).

## Testing / Packaging

### Automated coverage

CTest-backed unit tests cover:

- core runtime;
- assets;
- authoring;
- topology;
- persistence;
- UI primitives;
- terrain;
- physics;
- failure paths.

Windows scripts cover repository hygiene, package provenance, packaged startup, external projects, and bounded Terrain process scenarios.

### Package provenance

The packaged Sandbox records the following in `PACKAGE_INFO.txt`:

- commit;
- source state;
- configuration;
- toolchain;
- executable hash.

Packaging is transactional and preserves user data unless reset is explicitly requested.

### Automation and visual evidence

Application-local automation input ownership separates deterministic test pointer/keyboard events from ordinary physical input.

Screenshot captures record application state. Visual inspection remains required
for editor feel, rendering, and modeling quality.

The local [MCP QA harness](mcp-qa-harness.md) exposes sixteen bounded tools for
observation, persistent selection, selected-object camera focus, component mode,
face selection, extrusion, sculpting, strict simplification, radial-profile creation,
undo, redo, opt-in tracked framebuffer capture and receipt, scoped scene
Save/Reload, and clean exit. Native camera focus and tracked capture passed
actual Linux editor checks including new-only publication, collision recovery
and receipt readback, and the existing Windows package workflow passed the
capture/scene persistence checks. Native Linux scene save/reload retained
edited topology and correctly required confirmation on dirty reload. Radial
profile creation additionally passed native Linux editor checks through both
MCP and visible Scene Objects controls, including rejected admission, tracked
software-rendered capture, saved identity and cold reopen. The active asset
document prevents unsafe in-process scene reload. The successor Windows
package gates remain required.

See [building.md](building.md), [package-provenance.md](package-provenance.md), [repository-integrity.md](repository-integrity.md), and [showcase-assets.md](showcase-assets.md).

## Audio

- The renderer-independent runtime provides the supported Audio scope:
  confined resident PCM WAV, Ogg Vorbis, MP3, and FLAC loading, fixed-capacity
  generation-checked voices, Master/Music/SFX/Dialogue/Ambience/UI bus gains,
  listener orientation, distance attenuation and stereo panning, explicit
  per-bus mute state, deterministic interleaved stereo float-PCM mixing, and
  resident voice pause/resume/restart/seek/gain/pitch controls.
- Voices bind to borrowed production `henka_scene` and `henka_entity` objects.
  The mixer reads the live entity transform each mix operation, rejects stale or
  destroyed entities before they contribute, and exposes bounded diagnostics.
- Scene Documents v6 persist the authored Audio listener, emitter values, and
  resident/streamed storage choice; v1-v3 load with safe listener defaults,
  while v4 loads its authored listener and defaults emitter storage to resident.
  Legacy documents are not rewritten on load. Play applies the authored listener
  to the Audio system before emitter creation, while the graphical Sandbox may
  update it from the live production camera.
- The first integration coverage uses a real scene entity created through the
  public scene API and a WAV loaded through the confined file path. The packaged
  `--audio-smoke-test` additionally proves repository-owned WAV, Ogg Vorbis,
  MP3, and FLAC fixtures through both resident and metadata-first streamed
  asset-manager paths, live emitters, the mixer, and the SDL output boundary.
- The decoder boundary validates resident and metadata-first streamed Ogg
  Vorbis, MP3, and FLAC sources through the private decoder boundary. The
  public runtime has bounded caller-owned frame reads and stream-backed
  voices/emitters. The asset manager caches streams by canonical path alongside
  resident clips; in-place stream reload is validated for PCM WAV, Ogg Vorbis,
  MP3, and FLAC sources.
- Authored emitter configuration, authored listener, and resident/streamed
  storage mode persist in v6 Scene Documents. The Sandbox Play session can
  instantiate those emitters through the normal Game Authoring coordinator. The
  graphical Sandbox owns a client-only, caller-pumped SDL3 playback boundary
  with bounded queue/pump budgets, device diagnostics, event-driven recovery,
  authored-listener application, production-camera listener mapping,
  transactional stream recovery after device loss, and manager-owned resident
  supported-format reload that preserves borrowed clip identity.
- Object Details exposes the persisted Audio clip path, enablement, looping,
  spatial mode, resident/streamed storage, gain, pitch, bus, and attenuation
  range controls. Numeric edits validate transactionally before they update the
  authored object.
- The shared Script Host exposes typed `Audio.Play`, `Audio.Stop`,
  `Audio.Restart`, `Audio.Pause`, `Audio.Resume`, `Audio.IsPlaying`,
  `Audio.SetGain`, `Audio.SetPitch`, `Audio.SetLooping`, `Audio.SetSpatial`,
  `Audio.SetBus`, and `Audio.Seek` bindings to both Lua and HenkaScript in Play.
  They resolve the persisted object-to-emitter mapping and fail closed for
  missing or stale action targets. Long-form packaged content coverage, effects,
  and broader spatial/occlusion support remain in progress. The current runtime
  core and output boundary are single-owner for voice commands and mixing;
  device-thread synchronization remains outside this scope.

## Known Gaps

Henka remains early-stage. The native workspace is not a complete production editor or project-authoring suite.

Major open areas include:

- dedicated 2D workflow;
- advanced Audio effects, broader spatial/occlusion support, and long-form
  packaged-content coverage;
- end-user project script behaviors;
- full Character Controller movement;
- advanced physics;
- broader renderer backends;
- mature Game/Play workflows;
- advanced asset authoring;
- hierarchy and prefab authoring;
- complete production animation and rigging beyond the native persisted and viewport authoring foundations;
- texture painting beyond the bounded UV Atlas Paint 64 pixel tile;
- broader automatic UV unwrap beyond bounded planar, cylindrical,
  spherical/ellipsoidal, convex automatic atlas and harmonic disk charts;
- complete scene serialization;
- remaining renderer and Terrain visual validation.

The Giraffe and Rocket are deterministic imported/generated reference assets maintained by the repository. They exercise current import, material, editing, persistence, packaging, and rendering workflows when explicitly loaded by showcase or regression paths. They are not ordinary startup content and do not establish complete arbitrary production-asset authoring coverage. See [showcase-assets.md](showcase-assets.md).

The HSCN v28 2D presentation API projects supported file-backed planar content into an independent canonical scene, resolving managed atlas identities and project-root tile/animation assets. It rejects unsupported components. The projection is not a complete 2D editor or normal Game Authoring Play workflow.

### Staged production primitive expansion

Native editable grid, hollow tube, torus and upright capsule constructors use shared stable vertices, bounded descriptor capacities, real polygon topology and per-corner UVs. Grid dimensions and subdivisions, tube inner/outer radius and height, torus major/minor radius and both ring resolutions, and capsule radius, cylindrical height and hemisphere resolution are independently configurable through the public API. The three closed primitives preserve manifold connectivity; tube caps are flat with explicit hard edges, and parametric UV discontinuities retain explicit seams. The Scene Objects panel exposes all four through the native asset controller, with existing HAMS and manifest persistence. Existing primitive kind values are unchanged; new values extend the manifest vocabulary and older readers may reject new kinds. Regression sources cover exact topology counts, winding, UV ranges, bounds, invalid dimensions and capacities, scene creation, asset save and reload. Native procedural primitive runtime regressions pass in Windows Debug and Release; graphical workflow acceptance remains outstanding.

### Staged surface modifier expansion

The ordered native modifier evaluator now includes whole-mesh triangulation, one-level Catmull-Clark subdivision with adjustable linear-to-smooth interpolation, and positive thickness generation for valid coplanar open manifold sheets. Subdivision creates shared face/edge points, retains original vertex identities, generates fresh edge/face identities, respects explicit hard creases and boundary rules, interpolates face-corner UVs, and preserves material regions and split-edge seam flags. A union-find over face corners verifies connected vertex fans, reciprocal edge incidence and consistent winding before topology-changing surface operations. Solidify generates an oppositely wound back surface and bridges all real boundary loops, including holes, with hard side walls and corner UVs. Closed or noncoplanar shells, loose components, disconnected vertex fans and capacity-invalid outputs fail without source publication. The algorithm assumes geometrically valid, non-self-intersecting source polygons and does not certify arbitrary global self-intersection or curved-shell offsets. The existing editor modifier panel exposes all three additions; triangulation can precede nonlinear deformation in one stack. Regression sources cover cube counts and analytic vertex positions, hard creases, open-grid boundary rules, bow-tie rejection, a sheet with a hole, closed shell rejection and triangulate/twist composition. Native surface modifier runtime regressions pass in Windows Debug and Release; representative performance, graphical acceptance and a continuously evaluated dependency graph remain outstanding.


### Additional bounded modeling controls

The native editor includes positive length-threshold triangle refinement, an explicit-budget triangle Simplify modifier with transactional preview and strict target acceptance, viewport sculpt capture with release-to-preview, explicit local-axis sculpt symmetry and UV Atlas Paint 64 with transparency, single-stroke undo/redo and TGA export. Modeling projects versions 2 and 3 store the committed tile and stored modifier recipe; version 1 loads empty defaults. Version 3 publishes an immutable mesh generation and then commits its manifest with editor metadata. Standalone HAMS does not store these project-level fields. See [native authoring](authoring-mesh.md) for scope and limitations. The existing proportional component-move operator and one-ring Soft Move controls
already provide topology-based falloff; wider live soft-transform ergonomics remain
separate completion work. Symmetric brush options are session-local and saved geometry
uses the existing native persistence/history contract. Individual graphical acceptance and integrated-candidate validation remain open.

### Controller stride sampling

Native Play carries fractional loop ticks through joint interpolation for both sides of a fade. The stride clock owns those offsets. Integer clip queries remain whole ticks. Use the committed joint palette for spatial observations. This improves straight travel timing but does not constrain feet to surfaces during turns. A significant signed heading change during a non-turn fade is deferred to the next transition boundary rather than lost; an already incoming turn covers that reorientation. Stopping or losing ground clears the deferred turn, preventing stale playback on the next start. Native controller fixtures exercise both turn directions, braking/restart, rotated actor/equipment, and the unchanged ordinary gait capture path. This does not implement planted-foot locking or inverse kinematics.
