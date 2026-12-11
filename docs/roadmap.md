# Roadmap

Henka Engine is an early-stage open source C17 game engine and integrated development workspace. The current roadmap completes the integrated 2D and remaining 3D product workflows on one shared architecture, followed by first-class 2.5D composition.

> **Roadmap status:** This page describes direction and priority. It does not define a release schedule. Capability claims remain governed by the current implementation and the repository's capability documentation.

## Contents

- [Current focus](#current-focus)
- [Planned capability progression](#planned-capability-progression)
- [Near-term priorities](#near-term-priorities)
- [Character Controller](#character-controller)
- [Scene Hierarchy / Parenting Maturity](#scene-hierarchy--parenting-maturity)
- [Prefabs / Reusable Scene Objects](#prefabs--reusable-scene-objects)
- [Roadmap dependency map](#roadmap-dependency-map)
- [Workspace and tools](#workspace-and-tools)
- [Automation and tool integration](#automation-and-tool-integration)
- [Game authoring foundation](#game-authoring-foundation)
- [Asset and material workflow](#asset-and-material-workflow)
- [2D and 2.5D direction](#2d-and-25d-direction)
- [Integrated modeling and content authoring](#integrated-modeling-and-content-authoring)
- [Persistence and undo/redo](#persistence-and-undoredo)
- [Scripting and behavior authoring](#scripting-and-behavior-authoring)
- [Game-completion and future engine systems](#game-completion-and-future-engine-systems)
- [Platform targets](#platform-targets)
- [Release systems](#release-systems)
- [Roadmap completion principle](#roadmap-completion-principle)

## Current focus

Henka is expanding its native 3D runtime and integrated editor into a practical game-development environment. Renderer and native modeling foundations are available within documented limits. The editor supports editable transforms, scene naming, New Scene, transactional Save As, Open Scene with a refreshable, paginated, filterable scene catalog, Move Scene with manifest rollback, duplication, confirmed deletion of inactive non-startup scenes, independent project startup-scene selection, Reload, and Save/Discard/Cancel protection for dirty Scene Document, Terrain, and staged project startup-scene settings during transitions and window close. Remaining workflow priorities include broader project-wide dirty-state handling, multi-scene project management, hierarchy and object-organization persistence, remaining component-authoring workflows, and continued editor usability improvements.

Current completion campaigns, in priority order, are 2D production integration, advanced sky and weather, native modeling/content authoring, and remaining game-authoring dependencies. Shared fixes may be completed earlier when required by an active capability. A campaign closes only when its supported authoring, persistence, runtime, package and validation paths agree.

The remaining 3D roadmap covers:

- Asset and material workflows, physics, scene authoring, reusable objects, cameras, terrain, and lighting.
- Scripting, character movement, audio, networking, and dedicated-server integration.
- Editor usability, packaging, external projects, and animation.
- Integrated validation of the complete 3D workflow alongside the active 2D completion campaign.

See [Current Capabilities](current-capabilities.md) and the [Engine Completion Matrix](engine-completion-matrix.md) for implemented features and known limitations.

## Planned capability progression

The major engine capability inventory is listed below. The numbering identifies areas, not a mandatory serial implementation order; current campaign priority is defined above.

1. **Rendering quality and reliability**.
2. **Native 3D modeling and content authoring**.
3. **Asset import and material workflows**.
4. **Physics and collision workflows**.
5. **Scene creation, persistence, and project management**.
6. **Reusable scene objects and prefabs**.
7. **Cameras and viewport navigation**.
8. **Terrain and world authoring**.
9. **Lighting, skies, and environments**.
10. **Scripting and behaviors**.
11. **Character movement and control**.
12. **Audio authoring and runtime integration**.
13. **Networking and dedicated servers**.
14. **Editor usability and workspace workflows**.
15. **Packaging, distribution, and external projects**.
16. **Animation and character production**.
17. **Integrated 3D development workflow and validation**.
18. **First-class 2D engine support**.
19. **First-class 2.5D engine support**.
20. **Integrated 3D, 2D, and 2.5D workflows**.

First-class 2D is already under active development. First-class 2.5D integrates the mature 2D and 3D foundations after their relevant product boundaries close. Existing 2.5D camera presets are not full 2.5D support.

```mermaid
flowchart LR
    Shared[Shared runtime and authoring]
    TwoD[2D product completion]
    Sky[Advanced sky and weather]
    Modeling[Native modeling and content]
    ThreeD[Remaining 3D and gameplay]
    Hybrid[Integrated 2.5D]
    All[Whole-engine acceptance]
    Shared --> TwoD --> Sky --> Modeling --> ThreeD
    TwoD --> Hybrid
    ThreeD --> Hybrid --> All
```

## Near-term priorities

- Complete the 2D asset and scene-authoring path, editor mode, Play orchestration, package and external-project acceptance; preserve one transform and physics writer per entity.
- Complete advanced sky and weather through authored clock/track bindings, production controls, deterministic playback, rendered consistency, resource budgets and representative device acceptance.
- Close native content-production gaps in modeling, material/texture authoring and character animation with actual project save/reopen and runtime evidence.
- Extend multi-scene project workflows and broaden unsaved-change tracking beyond the currently protected Scene Document and Terrain transitions.
- Complete hierarchy and object-organization behavior across editing, history, persistence, runtime, and packaged workflows.
- Finish remaining component-authoring workflows and improve asset/material authoring, camera navigation, and editor control usability.
- Strengthen graphics correctness, performance, platform compatibility, and packaged execution across the documented hardware baseline.
- Maintain stable identities, transactional edits, versioned data, and external-tool compatibility.
- Expand the Action API with versioned semantic operations, capability discovery, permission boundaries, dry-run behavior, auditability, and structured errors.
- Verify each supported workflow through executable regressions and representative product and external-project tests.

## Character Controller

> **Status:** Foundation; collision-aware planar movement is available and broader movement support is planned as part of 3D development.

The public Character Controller foundation currently supports a real dynamic
upright capsule body, bounded planar input, optional acceleration and
deceleration and airborne-control tuning, grounded jump queuing, stale-body rejection, explicit
teleporting through the physics transform contract, configurable slope-aware
grounding classification, accepted ground-normal reporting, contact-aware
planar sliding against blocking contacts, and caller-owned fixed-step
participation. The current foundation also traverses supported walkable planes
through the shared fixed-step collision path and inherits motion from a live
kinematic support body. Stale support identities are ignored during movement
and cleared by the next synchronized contact update. Full first-person,
third-person, and general character movement remains current development.
Capsule half-height zero remains sphere-equivalent for compatibility. An
optional live scene/entity link keeps the controller's scene representation
synchronized through the normal physics transform path after creation,
teleport, and successful fixed steps; stale or replaced scene entities do not
receive writes.

Value-owned controller settings are available in the Scene Document and are
consumed by Play. The current format persists the settings and loads the prior
format with the controller component disabled. A stopped Play session may
apply a transient controller override without mutating authored document data.

The runtime camera foundation now follows a live generation-checked scene
entity through target-local offsets, immediate positioning, and bounded
positional smoothing. Collision-aware camera motion, first-person and
third-person rigs, and camera blending remain current development.

### Target capability

The production foundation should cover:

- grounded detection and stable floor classification;
- walking and running with configurable acceleration and deceleration;
- jumping, falling, and gravity integration;
- configurable movement speed and movement policy;
- advanced slope traversal and surface response;
- stairs and bounded step handling;
- ledge and contact behavior;
- advanced moving-platform participation and platform-relative motion;
- crouch and stand-clearance checks;
- advanced collision recovery and wall/contact handling;
- configurable step height, skin/contact margin, and surface response;
- first-person and third-person use;
- keyboard, mouse, and gamepad integration through the real input boundary;
- one authoritative physics/movement relationship;
- animation hooks;
- Audio and footstep hooks;
- scripting/gameplay APIs;
- persisted authored settings;
- deterministic tests and real production-object integration tests;
- packaged and external-project validation;
- architecture compatible with later gameplay networking.

### Integration expectations

The controller must consume the same authoritative scene/entity, transform, input, camera, physics, Audio, scripting, and future animation boundaries used elsewhere in Henka. Completion evidence must exercise those production boundaries.

### Completion direction

A mature controller should remain stable across slopes, steps, moving platforms, pause/resume, scene save/load, runtime Play, package execution, and supported external projects. Blocked standing, invalid grounding, stale entity ownership, and unsupported movement states require explicit predictable outcomes.

## Scene Hierarchy / Parenting Maturity

> **Status:** In Progress; runtime, Scene Document, Scene Objects/Object Details, and bounded Game Authoring history foundations are connected, while broader cross-subsystem and project maturity remains open.

The runtime hierarchy foundation establishes an authoritative composition model
for real Henka objects, including deterministic direct-child enumeration and
root enumeration. The Scene Document bridge applies persisted hierarchy and
synchronizes runtime reparenting for bound document identities. The Scene
Objects panel and Object Details hierarchy controls project and mutate that
canonical relationship without introducing a second hierarchy authority. The
public Action API exposes transactional parent and unparent operations with
explicit keep-local and keep-world behavior, and bounded Game Authoring history
replays supported hierarchy transactions through the same bridge. Broader
subsystem transform propagation, project serialization, and package-level
hierarchy proof remain open.

### Core hierarchy

The hierarchy should support:

- root, parent, child, sibling, and deeply nested descendant relationships;
- stable parent/child identity;
- deterministic traversal and ordering where ordering matters;
- cycle prevention and stale-parent rejection;
- safe mutation during editor and runtime operations;
- explicit ownership and destruction behavior;
- bounded traversal for malformed or hostile data.

### Transform authority

Local and world position, rotation, and scale must propagate through the hierarchy. Reparenting should support explicit **keep world transform** and **keep local transform** behavior where appropriate.

Rendering, physics, Audio, cameras, scripting, animation hooks, networking, persistence, and Play sessions must observe the same transform truth.

### Authoring and persistence

Hierarchy maturity includes:

- tree/outliner presentation through the current Scene Objects projection;
- selection synchronization with the viewport;
- parent, unparent, reparent, and subtree duplication through supported runtime/authoring APIs;
- broader editor subtree duplication with new stable identities and correct internal reference remapping;
- bounded undo/redo for supported hierarchy edits, with broader cross-subsystem history still open;
- exact save/reload round trips for supported persisted parent identity;
- safe lifecycle behavior when roots, parents, children, or subtrees are destroyed;
- broader package and external-project verification.

Weapons attached to hands, Audio emitters attached to world objects, cameras attached to player rigs, and lights attached to vehicles should all consume this hierarchy.

## Prefabs / Reusable Scene Objects

> **Status:** Available within the bounded 3D Prefab scope; nested composition, ambiguous membership migration, and cross-project relocation resilience remain future expansion.

The runtime prefab foundation captures bounded scene snapshots and instantiates
independent normal Henka scene objects with traceable source relationships. Its
public mapping handle resolves captured source indices to live instance
entities for both root-level and under-parent instantiation, while retaining
the target scene as a borrowed owner. It also composes a captured root beneath
a live scene entity using a local root transform, which supports runtime
attachment to existing gameplay hierarchies.
The runtime API also supports transactional refresh from a live source root.
Successful refreshes replace the bounded snapshot and increment its in-memory
 revision; newly created instances record the revision they captured. A failed
refresh preserves the prior snapshot and a successful refresh propagates the
supported presentation, tags, flags, bounds, logical selection ownership, and
non-overridden manager-owned material-asset state into existing mapped
instances. Current local scene edits are adopted before refresh: the root
remains instance placement and changed non-root transforms remain instance
overrides. Scene Document save/reload preserves supported instance state, and
HSCN v26 retains explicit local-transform override metadata for non-root
prefab members. Per-instance state belongs to the Scene Document, not the
reusable `.hprefab` source asset; that asset format does not store per-instance
material override payloads.
Asset-backed `.hprefab` persistence, stable serialized identity and revisions,
 and Scene Document startup materialization now exist within the bounded
 runtime/project-open path. Core structural reconciliation, mapped duplication,
 mapping detach, and manager-owned asset-backed instance material override
 ownership have runtime primitives. Game Authoring proves Prefab material
 override save/load, provides bounded durable manager-owned unpack, and now
 owns explicit instance Apply/Revert semantics for supported transform/material
 overrides through the existing Scene Document plus Game Authoring history.
 Apply records instance state without silently rewriting the reusable Prefab
 asset; Revert restores current source state. Object Details now exposes Create,
 Apply, Revert, Unpack, and Delete Instance while Asset Browser remains the
 Place/Place Under Selected authority. Packaged Sandbox and external-template
 public Prefab workflows now provide the bounded package/consumer proof.

### Core prefab capability

A prefab system should provide:

- stable prefab asset identity;
- traceable source-to-instance relationships;
- real scene-entity instantiation;
- preserved hierarchy and component data;
- explicit inherited and overridden values;
- instance-specific overrides;
- source-change propagation that preserves intentional overrides;
- structural reconciliation when children or components are added or removed;
- duplication, unpacking, and deliberate apply/revert operations;
- persistence of source identity, instance identity, mappings, overrides, and schema/version information;
- asset move/rename resilience through stable identity;
- cycle prevention for nested prefab dependencies;
- safe failure for missing, stale, corrupt, or unsupported sources;
- undo/redo participation;
- package and external-project validation.

### Composition direction

Prefab architecture should support nested reusable objects, controlled variants or an equivalent composition mechanism, runtime spawning, Character Controller integration, Audio emitters, scripting, imported assets, future networking, and future Smart Objects.

Advanced nested prefab and variant behavior may be staged. Unsupported behavior remains explicitly documented during staged development.

## Roadmap dependency map

Several later systems depend on shared foundations.

| Cluster | Dependency direction |
| --- | --- |
| Character gameplay | Character Controller → Input → Camera → Physics → Animation → Audio → Gameplay AI → Networking |
| Scene composition | Scene Hierarchy → Asset Identity → Prefabs → Persistence → Streaming → Smart Objects → Large Worlds |
| Content | Asset Pipeline → Materials → VFX → Vegetation → Water → Animation → Audio → Packaging |
| Game completion | Runtime UI → Input → Localization → Accessibility → Save Games → Project/Build/Export |
| Shipping and scale | Profiling → Loading/Streaming → Large Worlds → Packaging → Crash Diagnostics → Team Workflows |

The table expresses dependency leverage. Individual systems may overlap during development.

## Workspace and tools

Henka is building a practical developer workspace in layers.

### Current workspace foundations

1. Docked panels with a dedicated Scene View.
2. Native detached tool windows with matching production-panel content, close-to-redock recovery, bounded virtual-screen placement persistence, and title-bar drag-back recognition.
3. Resizable occupied dock regions, validated split topology, tab grouping/reordering, bounded layout history, named layout slots, and reset-layout recovery.
4. Scrollable panel bodies with bounded wheel/touchpad ownership, persistent collapsible property groups and scroll offsets, fixed panel headers, integrated scrollbar behavior, and bounded presentation-only Object Details group ordering.
5. Visible workspace and viewport interaction diagnostics.
6. A multi-window platform foundation with a separate native test panel for render and event-routing validation.

Current runtime foundations also include rigid-body physics v1: fixed-step worlds, static/dynamic/kinematic bodies, sphere/AABB/plane collision, impulse response, friction, restitution, trigger events, raycasts, opt-in Sandbox QA controls, and viewport selection highlighting for the selected real scene object.

Viewport/editor tooling is a Foundation with active usability work: Scene View,
Compass navigation, docked and detached panels, layout persistence, bounded
interaction diagnostics, and early authoring surfaces are implemented. Native
desktop feel, broader hierarchy/project workflows, and complete manual
interaction QA remain open. Object Details now includes a World Transform
Inspector for numeric position, rotation, and scale editing through Game
Authoring.

### Planned workspace improvements

1. Complete native desktop feel and manual QA for detached controls and title-bar drag-back redocking.
2. Add an in-window controls editor for the existing local keybinding profiles.
3. Add a detachable Scene View after multi-window rendering and viewport input are dependable.
4. Mature Scene Hierarchy / Parenting on the available runtime foundation.
5. Add prefab editor authoring, persistence, and source-change behavior on the
   available runtime snapshot and hierarchy foundations.
6. Extend undo and redo to more basic scene operations.
7. Extend settings/save-slot and HAMS authoring persistence into a complete scene/project save and load workflow.

## Automation and tool integration

Henka's local Action API provides a supported way for tools and tests to submit validated engine operations and receive structured results through engine-owned authority.

Future automation integrations can build on this API as the underlying contracts become deterministic, inspectable, and safe.

### Readiness gates

An MCP-compatible tool adapter is an option after these foundations are dependable:

1. Action targets use persistent Scene Document identities.
2. Action schemas and capability discovery are versioned.
3. Authoring, scene, asset, Play-session, and inspection operations have explicit authority and transaction boundaries.
4. Requests support bounded validation, dry-run behavior where meaningful, structured failures, and sufficient result state.
5. Local permission and user-approval boundaries protect capabilities outside the exposed tool surface.
6. Agent actions produce auditable diagnostics compatible with the executable validation harness.
7. Visual evidence remains a separate authority for appearance, readability, anatomy, composition, material response, and other visual properties.

### Planned integration

Once those gates are met, a thin standards-oriented adapter could expose the Action API to local development tools. An MCP-compatible semantic tool surface is one candidate; WebMCP-compatible integration may apply if Henka has an appropriate browser or web-hosted surface.

Engine authority, validation, transactions, identity, undo boundaries, diagnostics, and test evidence remain inside Henka. The protocol adapter should stay transport-level infrastructure.

Adapter compatibility depends on stable capability-discovery, schema, permission, and transport conventions.

UI automation validates reachability, hit geometry, and presentation through the graphical editor. Henka's semantic Action API can provide deterministic authoring and inspection coverage for matching operations; API results complement rather than replace user-interface and visual validation.

## Game authoring foundation

> **Status:** Foundation

The Sandbox has a bounded Game Authoring V1 slice sharing Scene Document, runtime scene, physics, workspace, scripting, and persistence boundaries.

### Available

1. Persistent Scene Document object IDs mapped through a bounded adapter to generation-checked runtime entities.
2. Authored Physics and Interaction values in Object Details for registered scene objects.
3. Confined, checksummed `.hscene` Save, Save As, Reload, and explicit Open operations with candidate validation and failure retention; Save As creates a new project-relative scene without overwriting existing scenes and updates the startup-scene manifest transactionally; the Open Scene Startup action stages a project-setting change without replacing the active document; Save commits it with the project save, Discard restores the saved selection, and Cancel retains the draft; Open loads a chosen project-relative scene without changing the startup selection.
4. A dedicated Play session with Start, Pause, Resume, Step, Stop, an isolated runtime scene, and an active-session mutation/save barrier.
5. Bounded HenkaScript/Lua lifecycle adapters, a callable VM, language-neutral host schema, typed host dispatch, isolated Play Scene Document binding, bounded behavior state, and explicit mixed-language event routing.
6. Bounded Inspector creation and transactional attachment of Lua/HenkaScript behavior templates.
7. A bounded compiler-backed source editor with Edit, Save, Revert, and Reload actions plus compiler/backend diagnostics.
8. Candidate-first transactional behavior reload at the Play-session seam.
9. Move a saved scene to an unused project-relative path; update the startup
   manifest when moving the startup scene, preserve active in-memory edits,
   and roll back the file move if manifest replacement fails.

### In Progress

1. Broader registration and materialization of imported and externally-authored objects.
2. More complete source, renderer/material, hierarchy, and scene/project serialization while retaining runtime-resource ownership boundaries.
3. Numeric and component inspector editing beyond the current World Transform
   Inspector, richer gameplay components, and expanded manual packaged
   validation.
4. Broader Inspector behavior authoring and debugger presentation.

### Planned

1. Broader hierarchy and scene-graph organization beyond the current bounded
   parent/unparent controls, plus a complete project serializer.
2. Broader gameplay systems, input mapping, controllers, animation, and production game-debugging workflows.
3. Mature project-level scripting workflows beyond the current bounded foundation.

## Asset and material workflow

The asset pipeline has a manager-owned metadata, dependency, import, fallback, and material-instance foundation.

### Foundation

1. Asset metadata and texture dependencies are manager-owned and inspectable.
2. Bounded glTF/GLB scene/PBR import and bounded OBJ import are available within their documented interchange subsets.
3. Missing-asset fallback behavior is explicit and validated.
4. Texture dependencies, scalar/vector values, alpha mode, and semantic PBR material-instance overrides can be inspected and edited transactionally.
5. External templates have bounded asset-root and consumer-validation paths.

### Current development

1. Continue strengthening asset cache ownership, identity, retry, metadata, and failure-output contracts on the published path-specific mesh fallback/retry identity boundary.
2. Continue texture/material assignment and material-editing usability on the existing manager-owned transactional path. Object Details now starts an explicit slot-targeted texture picker in Utility > Assets; texture selection remains non-mutating until Apply, and Clear/Inherit remain explicit transactional actions.
3. Improve external project configuration and asset-root guidance across the validated templates.

### Future work

1. Broader model import coverage beyond the current bounded glTF/GLB and OBJ subsets.
2. Dedicated user-authored material-file authority, text-entry import, drag/drop, and dependency-graph tooling.
3. Shader selection and procedural shader planning with safe parameter handling.

Procedural shader work should follow sufficient material-system maturity.

## 2D and 2.5D direction

Henka develops first-class 2D and 2.5D workflows on the same canonical engine architecture. Dedicated 2D runtime systems are implemented and 2D product integration is a current priority. Full 2.5D deliberately composes the mature shared systems.

### First-class 2D development

The current bounded runtime includes canonical XY transforms and camera math, scene-owned sprites and explicit ordered GPU submission, sparse tile layers with H2TM persistence and render/collision adapters, fixed-tick clip events and state graphs with HAG2 asset persistence, swept box controllers, and a separate convex rigid-body world with joints, exclusive scene linkage and H2PW checkpoints. The experimental animation and physics workbenches and saved-scene preview are not production editor modes. This staging candidate adds managed RGBA8 atlas bindings, HSCN v26 sprite, tile-layer, tileset reference, authored player, camera profile, parallax/repetition, lighting, particle and independent sprite animation persistence, transition editing and bounded graph history, geometric picking, and a dedicated document presentation projection. The follow-on candidate integrates single-player fixed-tick static collision, optional graph animation and camera following with trigger events. A further candidate connects bounded camera profiles, repeating parallax and static per-fragment point lights with masked hard shadows. A further candidate integrates deterministic sprite emitters, additive blending and finite bursts on actual tile-entry and animation-state-entry events. The next candidate adds independent graph actors sharing immutable HAG2 assets and the atomic Play/inspection timeline. Native integration acceptance is pending. Production sprite/tilemap editor authoring, generalized physics/behavior Play orchestration, mixed-dimensional composition, and packaged/external 2D acceptance remain open. See [2D foundations](2d-foundation.md) for exact contracts.

### Current 2.5D camera foundation

The existing 3D editor already contains useful camera-side foundations:

1. Perspective 3D, side, top-down, and isometric camera presets.
2. Stable exact-vertical top-down camera basis handling.
3. Orthographic zoom and frame-selected sizing.
4. Sandbox controls and local persistence for the selected camera preset.

These foundations remain supported. First-class 2.5D remains planned after 3D and 2D.

### Deferred first-class 2.5D work

First-class 2.5D begins only after both the general 3D and first-class 2D boundaries are closed. It should compose the completed systems rather than introduce a third scene, project, history, selection, physics, scripting, prefab, camera, material, or asset authority.

Expected work includes:

1. Sprite-facing quad and texture-sampling foundations where the mature shared renderer needs them.
2. Transparent and cutout material/render-state behavior for supported hybrid profiles.
3. Sprite and texture-region data reused from first-class 2D.
4. Deliberate layered-depth, world-depth, and deterministic sorting policy for mixed 2D/3D content.
5. Parallax and billboarding/orientation policy.
6. Movement-plane and physics-axis constraints with one authoritative physics domain per entity.
7. Tools for deliberate 2D-style layout and constrained gameplay in 3D space.
8. Mixed 2D/3D persistence, Play, package, external-project, visual, and regression proof.

## Integrated modeling and content authoring

Integrated authoring is already underway as part of the current 3D completion path, including modeling and content authoring. Current 2D and future 2.5D work should reuse the stable renderer, asset, persistence, history, scene, and workspace boundaries established here instead of running as parallel authoring tracks.

### Implemented Foundation

1. Editable authoring data is separated from evaluated runtime meshes, render
   buffers, collision data, and material-instance state.
2. Objects and mesh elements use stable identities with connectivity, boundary,
   material-region, UV, smoothing, and hard-edge metadata.
3. Transactional authoring operations validate candidates before commit and
   provide bounded undo/redo plus evaluated mesh replacement.
4. Object, Vertex, Edge, and Face workflows include component selection,
   connected selection, bounded edge-loop/ring selection, soft movement, and
   axis-constrained movement.
5. Published Vertex operations include Merge Center, Merge Active, Merge by
   Distance, Connect Vertices, Dissolve Vertex, Delete Vertex, and Vertex Bevel.
   Bounded Vertex Extrude is available for connected open boundary vertex fans,
   including the one-face corner case, compatible closed interior vertex-fan
   offset/cap replacement, compatible connected closed interior vertex-fan
   regions, pairwise fan-disjoint boundary-vertex batches,
   contiguous same-face boundary-vertex chains, and pairwise-distinct batches
   of loose vertices. The closed-fan operation preserves the original selected
   vertex as a loose vertex rather than publishing a non-manifold side wall.
   Disconnected, loose-edge, disconnected-overlapping, branching, mixed-metadata, and
   incompatible-normal fan cases fail closed; compatible closed fans preserve
   per-face material and smoothing metadata; broader interior surface-connected
   Vertex Extrude remains future work.
6. Non-destructive topology analysis and explicit transactional safe repair are
   available. Repair can remove enabled isolated vertices, exact
   metadata-preserving duplicate faces, and degenerate faces. Unsafe winding,
   UV, material, smoothing, and non-manifold changes are rejected.
7. Face winding flip for one or a bounded unique face selection, bounded
   vertex-disjoint face-normal translation, disconnected or full-edge-connected face inset, face extrude, bounded
   disconnected or full-edge-connected planar bevel rings, bounded disconnected or full-edge-connected face subdivision, deterministic planar face triangulation for one or
   a bounded vertex-disjoint face selection,
   transactional selected-face deletion,
   planar UV projection, bounded per-face transforms,
   selected-island UV scaling/packing, deterministic all-island UV packing,
   planar-chart UV unwrap, seam detection, Make Editable, HAMS
   persistence, material promotion, and
   supported PBR material-instance editing are available in the bounded
   workflow.
8. The bounded bridge operation connects two distinct compatible boundary edges
   from different faces with one transactional quad while preserving source
   material, smoothing, and endpoint UV data. It also connects two disjoint,
   equal-length compatible boundary-edge chains, or a bounded even selection
   of independent compatible chain pairs, with one transactional quad per
   paired edge, using deterministic open-chain endpoint or closed-loop cyclic
   pairing. A selected closed boundary edge loop can also be filled
   transactionally with one metadata-compatible polygon. Branching bridge and
   generalized split workflows beyond the bounded standalone loose-edge
   midpoint and pairwise-disjoint batch operations remain future work.
9. HAMS preserves explicit loose vertices and standalone wire edges with stable
   IDs and bounded reusable storage. The topology overlay presents those source
   vertices and wire edges for inspection.
10. The shared modeling-operator session and Authoring panel provide bounded
   explicit-axis extrusion for one or a bounded batch of selected loose
   vertices, or one standalone edge, with numeric Preview, Cancel, and
   transactional Apply. The session also routes the bounded two-vertex
   Connect Vertices operation through Preview, Cancel, Apply, and undo/redo.
11. Homogeneous wire-only and isolated-vertex-only sources have bounded
    renderer-backed line and point evaluation. Mixed surface/wire/point sources
    use bounded multi-primitive renderer ownership without dropping valid loose
    components.
12. glTF/GLB and OBJ import remain supported production boundaries with the
    documented interchange and authoring limitations.

### Current Development

#### Edge topology and authoring UX

- Bounded single-edge and pairwise-disjoint batch dissolve, plus single-edge
  deletion of an incident face set
  are available within their supported domains. Face-backed edges also support
  bounded pairwise-disjoint batch deletion when endpoints and incident faces
  are disjoint. Standalone wire edges support bounded pairwise-disjoint batch
  deletion while preserving vertices; mixed or overlapping selections fail
  closed.
- Standalone boundary-edge bevel, bounded multi-edge boundary bevel,
  same-face boundary bevel with shared-endpoint corner caps, and compatible
  interior-edge bevel for isolated two-quad patches, pairwise independent
  selections, and covered connected quad strips are available.
- One Loop Cut accepts a validated factor across a compatible open quad strip or
  closed ring, and uniformly spaced multi-cut accepts the same supported strip
  and ring domains with Preview/Refresh and explicit Apply/Cancel publication.
- Edge mode provides signed-factor Edge Slide for one or more pairwise
  vertex-disjoint compatible open edge-loops or closed edge-cycles selected in
  one transaction through the shared modeling operator session.
- Edge mode can split one, a contiguous same-face boundary chain, or a bounded
  batch of independent boundary chains through the transactional source,
  render, and history boundary. It can also bridge two selected compatible
  boundary edges from different faces into one transactional quad, two
  disjoint equal-length compatible boundary-edge chains, or a bounded even
  batch of independent compatible chain pairs into one quad per paired edge,
  while preserving
  source material, smoothing, and endpoint UV data.
- Edge mode can fill one selected closed boundary edge loop with one
  deterministic polygon through the same source/render/history transaction.
- One compatible three-edge branching interior bevel fan around a valence-three
  vertex is available through the transactional bevel path. Complete closed
  interior edge fans around an interior vertex can be extruded as their
  enclosed face region through the canonical face-region transaction. Compatible
  simple connected interior-edge paths and
  bounded batches of independent simple paths are also available through the
  shared transactional route. A compatible closed interior edge cycle that
  exactly bounds one source face, or encloses a unique smaller connected face
  region, is also available through the same candidate-first face-extrusion
  transaction. Larger or ambiguous branching bevel/extrusion domains, other
  cyclic edge-loop domains, generalized Edge Extrude beyond the bounded
  single-edge, contiguous-chain, independent-chain boundary, simple-path, and
  uniquely enclosed closed-cycle, complete closed-fan, and general
  compatible intersecting loop-cut strip networks are available with canonical
  start-edge ordering; general branching, consumed-seed, duplicate-traversal,
  and otherwise ambiguous loop-cut networks remain in progress or planned.
  Generalized closed-loop, branching, and split bridge workflows remain future
  work.

#### Loose-component and surface-connected editing

- Bounded surface-connected extrusion for one open boundary edge, a pairwise
  batch on distinct faces, a contiguous same-face boundary edge-chain
  operation, or a batch of independent boundary edge chains is available
  through the shared modeling session and Authoring panel.
- Standalone wire-edge midpoint splitting supports one edge or a bounded
  pairwise-disjoint batch through the shared source, render, selection-history,
  undo, and redo boundary.
- Standalone wire-edge extrusion supports one or a bounded pairwise-disjoint
  batch through the same transactional operator boundary.
- Homogeneous line/point evaluation and bounded triangle/wire/point renderer
  ownership are available.
- Broader loose-component selection and editing workflows remain in progress.

#### Cross-cutting authoring work

- Strengthen transactional modeling, UV, material, persistence, and undo/redo
  paths with fail-closed failure behavior.
- Improve editor integration, authoring source/project workflows, and usability
  of existing operations.
- Keep showcase fixture provenance and production-quality authoring claims
  explicitly classified.

### Future Work

1. Generalized Vertex Extrude beyond connected open boundary fans and the
   bounded compatible closed-fan cap replacement, broader non-manifold or
   incompatible-normal fan handling, and broader vertex topology operations.
2. Generalized surface-connected Edge Extrude beyond the bounded boundary-edge,
   contiguous boundary-chain, and independent boundary-chain cases, broader
   edge-set operations,
   weld/split/bridge workflows, general branching or otherwise ambiguous loop-cut
   networks beyond compatible intersecting strips, and broader source export.
3. Broader automatic UV unwrap beyond planar charts, texture painting, rigging,
   skinning, and animation authoring.
4. Complete scene/project serialization and wider adapter-based interchange
   beyond the current bounded paths.

First-class 2D is in active integration; 2.5D remains a later composition goal. Both reuse the canonical scene, asset, history and persistence foundations.

## Persistence and undo/redo

### Foundation

Settings and save slots use confined paths, bounded identifiers, validated records, same-directory temporary files, flush/close-before-replace behavior, and failure retention of prior in-memory state.

Versioned HAMS authoring sources, bounded authoring project save/reload, the checksummed HSCN v26 `.hscene` Scene Document path, material history, and workspace layout history are also available.

### Current Development

The next persistence work extends these bounded foundations into broader scene/project data, imported-object and component coverage, more complete authoring history, and durable cross-workflow versioning while retaining transactional failure behavior.

### Future Work

A complete project-wide authoring serializer, broader project manifests, and remote or network-backed save policy remain future work beyond the current HAMS, `henka.project` startup selection, and HSCN v26 `.hscene` foundations.

## Scripting and behavior authoring

### Implemented Foundation

1. A versioned, language-neutral Script Host schema provides bounded typed gameplay API identities and diagnostics.
2. HenkaScript has a bounded lexer, parser, type checker, callable bytecode path, and allocation-free budgeted VM.
3. Lua 5.4.8 and HenkaScript have bounded lifecycle adapters for `OnCreate`, `OnStart`, `OnUpdate`, `OnFixedUpdate`, targeted interaction/contact signals, `OnDestroy`, and `OnStop`, with fail-closed budgets and deterministic missing-handler behavior.
4. The generation-checked behavior runtime owns lifecycle state, borrowed callbacks, synchronous non-reentrant dispatch, targeted authored-entity signal delivery, failure accounting, and bounded batch reports.
5. Scene Document behavior attachments persist stable IDs, enabled state, language identity, and confined project-relative `.lua`/`.hks` paths. The bounded asset loader validates those paths and source limits, owns each selected backend, and exposes mixed-language runtime descriptors.

### Current Development

#### Runtime and host boundaries

- Generalize runtime-entity and physics-body identity mapping around the Scene Document behavior runtime while keeping isolated Play-scene dispatch unable to mutate authoring state. The current bounded Play mapping is available foundation work.
- Extend the typed, non-reentrant Script Host dispatcher beyond the current Entity/Transform/Physics/Event slice and resolve required API bindings at load time.

#### Persistence and authoring ergonomics

- The bounded state store and explicit sidecar save/load seam are available.
- Inspector template authoring and transactional attachment are available.
- A bounded editable, compiler-backed source panel provides compiler-derived HenkaScript spans, diagnostics, and Save/Revert.
- Candidate-first transactional behavior reload is available at the Play-session seam.
- The source-panel Reload action is available.
- Broader Inspector authoring and debugger presentation remain in progress.

#### Events and lifecycle diagnostics

- Bounded queueing, Lua/HenkaScript emission, and `OnEvent` routing are available foundation work.
- Richer subscriptions, tooling, and lifecycle diagnostics remain open.

### Future Work

1. End-user project scripting workflows, debugger/diagnostic presentation, broader host APIs, and a stable script package/versioning policy.
2. Sandboxed script data schemas, deterministic replay integration, and wider editor tooling once the scene binding contract is stable.

## Game-completion and future engine systems

The following systems are part of Henka's broader direction. Their entries define planned work and do not change current capability status.

### Gameplay and player-facing systems

| System | Direction |
| --- | --- |
| **Runtime Game UI / HUD** | Fonts/text/Unicode, images, layout and anchors, HUDs, menus, widgets, inventory, dialogue, subtitles, tooltips, keyboard/gamepad/mouse/touch navigation, DPI handling, styling, accessibility, scripting, persistence, and animation. |
| **Full Input / Device System** | Keyboard, mouse, gamepad, hotplug, remapping, actions/axes, deadzones, curves, chords, hold/toggle behavior, local multiplayer assignment, haptics, accessibility, UI navigation, prompts, and scripts. |
| **Runtime Save Game System** | Save slots, checkpoints, profiles, settings, developer-defined state, entity/inventory/world state, versioning, migration, corruption recovery, atomic writes, autosave, and script access. |
| **Navigation / Gameplay AI** | Navmesh/pathfinding, queries, dynamic obstacles, steering, avoidance, crowds, line of sight, perception, patrol, navigation links, off-mesh traversal, behavior/state logic, debug tools, scripts, animation integration, and budgets. |
| **Runtime Camera Framework** | First-person, third-person, orbit, tracking, collision, smoothing, FOV, shake, blends, stacks, scripted/cinematic cameras, and split-screen groundwork. |
| **General Gameplay Infrastructure** | Layers, tags, component queries, metadata, events/messages, timers, delays, spawn/despawn, pooling, scene transitions, loading screens, async loading, background streaming, project settings, CVars, developer console, capture, and recovery hooks. |

### Physics, simulation, and world interaction

| System | Direction |
| --- | --- |
| **Advanced Physics Maturity** | Layers/masks, triggers, more shapes, compound colliders, CCD, joints, constraints, motors, springs, sleep, materials, moving platforms, controller support, ragdolls, vehicles, filtering, overlap/sweep queries, and diagnostics. |
| **Particles / VFX** | CPU/GPU particles, emitters, bursts, sprites/meshes, trails/ribbons, curves, forces, collisions, subemitters, flipbooks, decals, impacts, smoke, fire, sparks, weather, editor tooling, scripting, and performance controls. |
| **Decals / Projected Effects** | Impacts, dirt, blood, wetness, signage, graffiti, roads, damage, and local material effects through the real renderer. |
| **Vegetation / Foliage** | Grass, trees, shrubs, scatter, density, biomes, terrain integration, wind, interaction, LOD, culling, instancing, streaming, collision, shadows, and seasonal variation. |
| **Water** | Lakes, rivers, oceans, materials, waves, reflection/refraction, shoreline behavior, underwater rendering, depth/fog, buoyancy, gameplay interaction, wetness, terrain/weather integration, and scalability. |
| **Destruction / Breakables** | Break states, fracture/debris, physics, damage, VFX, Audio, persistence, scripting, networking, pooling, and future Smart Object semantics. |
| **Smart Assets / Smart Objects** | Semantic reusable objects whose physical/material/audio/VFX/gameplay properties drive real subsystem interactions such as fire, water, electricity, breakage, weather, pressure, and environmental response. |

### Content production and cinematic systems

| System | Direction |
| --- | --- |
| **Production Asset Database / Import Pipeline** | Stable IDs, source vs. derived assets, import/reimport, dependencies/invalidation, metadata, thumbnails, missing references, duplicate detection, move/rename, search/tags, cache/cook, hot reload, provenance/licensing, packaging, and large-project scaling. |
| **Material / Shader Authoring UX** | Material instances/functions, exposed parameters, live preview, textures, diagnostics, composition, graph or equivalent authoring, custom shader path, performance visibility, and generated-shader inspection. |
| **Cinematic / Sequencer** | Cameras, cuts, blends, animation, Audio, dialogue, events, activation, transforms, material/light changes, fades, VFX, scripts, and scene transitions. Scope is game cinematics and sequenced game events. |
| **Animation and character production** | Rigging, skinning, animation authoring, runtime animation systems, events, controller integration, and eventual character-generation workflows built on real Henka assets. |
| **Interactive Media & Streaming** | Local/network video to Henka textures/materials, provider-aware sources through permitted APIs/embed rules, controls, buffering/reconnect, adaptive streams, Audio routing, 3D positional Audio, scene persistence, scripting, and security/DRM/auth boundaries. |

### Networking and runtime scale

| System | Direction |
| --- | --- |
| **Gameplay Networking Above ENet** | Entity identity/replication, RPC/events, ownership/authority, relevancy, snapshots, interpolation, prediction/reconciliation, lag compensation, join-in-progress, scene sync, spawning, bandwidth/priorities, reconnect, sessions/lobbies, diagnostics, and controller integration. |
| **Large World Infrastructure** | World partition, origin rebasing or another precision strategy, async cell/asset/entity streaming, distance simulation, navigation, Audio, physics, save partitioning, and multiplayer relevancy. |
| **Loading / Streaming Architecture** | Unified asynchronous loading for assets, textures, models, scenes, terrain, Audio, animation, shaders, and world regions with cancellation, priorities, progress, dependencies, bounded memory, recovery, and thread-safe ownership. |
| **Replay / Deterministic Gameplay Capture** | Record inputs, events, state, timing, and network behavior for reproducible bugs, regressions, performance analysis, visual/gameplay review, and networking validation. |

### Shipping, extensibility, and developer workflow

| System | Direction |
| --- | --- |
| **Project / Build / Export Experience** | New-project flow, templates, project settings, targets/configurations, cook/build/package/run, platform presets, icons, versioning, dependencies, portable output, reproducibility, and external-project support. |
| **Profiling / Performance Tooling** | CPU, GPU, frame, memory, allocations, assets, textures, passes, draws, triangles, Audio, physics, scripts, networking, terrain, scenes, and frame captures. |
| **Developer Console / Runtime Debug Commands** | Commands, CVars, inspection, toggles, diagnostics, performance data, gameplay controls, log filters, dev-only safe commands, and script access with secure shipping behavior. |
| **Crash / Recovery / Diagnostic Pipeline** | Crash detection/context, build identity, project/scene context where safe, log preservation, recovery/autosave, privacy-aware diagnostic bundles, and readable reporting. |
| **Plugin / Extension SDK** | APIs, manifests, discovery, lifecycle, versions, dependencies, importers, components, editor/runtime extensions, permissions, docs, examples, and migration. |
| **Source Control / Team Workflow Support** | Deterministic serialization, stable IDs, minimal churn, merge-friendly formats, conflict handling, locks where needed, external modifications, and multi-user/source-control-neutral workflows. Built-in Git integration is optional. |
| **Modding / Runtime Extension Boundary** | Optional content packs, scripts, namespaces, sandboxing, permissions, versioning, dependencies, load order, and safe public game APIs. |

### Localization and accessibility

| System | Direction |
| --- | --- |
| **Localization** | String tables, locales, Unicode, plural handling, font fallback, localized assets/Audio/subtitles/dialogue, language switching, RTL groundwork, and missing-translation diagnostics. |
| **Game-facing Accessibility Framework** | Subtitles/captions, scalable UI, contrast and color-vision support, reduced motion/camera options, hold/toggle alternatives, remapping, visual/audio equivalents, and clear prompts. |

These systems should be prioritized by maturity, dependency leverage, and downstream unlock value.

## Platform targets

Henka's platform plan is explicit and staged.

| Platform | Direction |
| --- | --- |
| **Windows 64-bit** | Current validated primary desktop development and packaging target. |
| **Linux 64-bit** | Planned validated desktop and headless/server target. |
| **macOS** | Planned future desktop target. Renderer architecture should support a Metal-oriented production path. |
| **Android / iOS** | Evaluation after desktop platform and renderer abstraction maturity. |
| **Consoles** | Evaluation through platform-holder requirements and available SDK access when the engine reaches appropriate maturity. |
| **Web / WebAssembly** | Evaluation after runtime, renderer, threading, asset, and browser-hosting constraints are understood. |

### Renderer direction by desktop platform

| Platform | Renderer direction |
| --- | --- |
| **Windows** | Current OpenGL path; future Vulkan and Direct3D 12 backends through explicit backend isolation. |
| **Linux** | Vulkan as the preferred future modern backend, with OpenGL retained where practical. |
| **macOS** | Metal as the long-term native renderer direction. OpenGL is legacy on macOS. MoltenVK may be evaluated where it provides clear maintenance or portability value. |

### Platform acceptance

A platform becomes supported only after its claimed boundary has executable validation covering the relevant areas:

- configure and build;
- automated tests;
- runtime startup and shutdown;
- editor/workspace behavior where applicable;
- renderer and presentation where applicable;
- windowing and input;
- Audio;
- persistence and filesystem behavior;
- packaging and portable execution;
- external-project consumption;
- dependency acquisition and licensing;
- failure and recovery behavior.

Support labels should identify partial boundaries clearly. A headless/server path may mature before the graphical editor path on the same operating system.

## Release systems

Longer-term release work includes:

1. Additional scripting languages or extension support beyond the bounded V1 Lua and HenkaScript foundations.
2. Additional renderer backends and backend isolation for platform-specific APIs.
3. Release packaging and distribution.
4. Versioned builds.
5. Checksums and release verification.
6. Provenance for release artifacts.
7. Continued Audio maturity through remaining device lifecycle, streaming, format, editor, scripting, and packaged end-user workflow gaps until the Audio scope reaches its defined completion boundary.

These systems affect project structure, compatibility, safety, and long-term maintenance and require explicit design and validation contracts.

## Roadmap completion principle

An API, UI panel, test fixture, metadata record, or demonstration establishes only the scope it actually exercises.

A completed roadmap capability requires a real production subsystem, the intended user or external-consumer workflow, executable regression coverage, and the applicable persistence, packaging, platform, visual, auditory, performance, security, or external-project evidence.
