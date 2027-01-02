# Engine Completion Matrix

This matrix records the current engine boundary across the production
implementation, public APIs, editor paths, persistence, runtime use,
packaging, and executable validation. It is an evidence summary, not a claim
that every future engine feature is complete.

Review baseline: the matrix contents apply to the commit containing this file.
Detailed milestone sections retain historical proof boundaries; their original open statements are superseded only by later specifically documented implementation and evidence. See the [current character scope](character-authoring.md#current-scope-and-reading-order) for the distinction between workflow availability and production acceptance.
Exact commit identity, build provenance, and hosted Windows CI status are
recorded by the repository's validation systems; this document does not encode
a future `main` SHA or claim that an unpublished run has completed. The
Git-object candidate mechanism, canonical Windows dependency configuration,
repository integrity, public-content hygiene, documentation truth, and the
product-native modeling evidence boundary are published.

## Status rules

- **Available** means the declared supported scope is connected through the
  production path and has executable evidence at that boundary.
- **Foundation** means a real production subsystem or API exists, but one or
  more user-facing, persistence, runtime, package, or cross-subsystem links
  remain incomplete.
- **In Progress** means the supported scope is actively implemented but still
  has material gaps inside that scope.
- **Planned** means the capability has not materially entered the production
  implementation.

The scope column is part of each status. A future backend, advanced mode, or
larger workflow outside that scope does not lower the current status. A gap
inside the declared scope does lower it.

## Active capability closure checklist

Complete this checklist for each changed capability alongside its existing
matrix row and pull request. Record the affected capability, exact candidate
identity and evidence reference. For every applicable surface, record
**updated and verified**, **unchanged (with dependency evidence)**,
**not applicable (with reason)**, or **open (with the missing work)**.
An open applicable surface remains a visible closure gap; implementation or
unit-test success alone does not close it.

| Surface | Required review and update when affected |
| --- | --- |
| Core and public contract | Canonical implementation, public API, dependencies, input/error contracts, resource ownership and bounded execution. |
| Editor and production runtime | Real editor, normal Play, runtime and external-project paths; user controls, selection and interaction where applicable. |
| Manual native authoring parity | Every AI/programmatic authoring operation must be reproducible through supported native editor tools using the same canonical state and contracts. Verify actual manual creation, selection, editing, save/reopen, and undo/redo where applicable; scripts, APIs, diagnostic workbenches and generated files alone are not production editor acceptance. Record any missing or impractical editor workflow as open. |
| Asset and state lifecycle | Authoring, save/reopen, migration, undo/redo, import/export, recovery and ownership of persisted data where applicable. |
| Programmatic harness | Existing Action API, local semantic harness/MCP, CLI or supported headless interface, and discoverable capability schemas; expose applicable completed operations through canonical paths and validate the actual caller workflow. No duplicate state authority or arbitrary host access. |
| Behavior and fidelity | Representative executable interaction and rendered/perceptual evidence for claims that depend on appearance, physics, audio or timing. |
| Native artifact provenance | Exact build, authored inputs, native capture/export receipt, independent artifact hash and original/derivative lineage verified when applicable. A platform AI-generated classification blocks public showcase acceptance pending transparent provenance review; untested platforms remain unknown. See [native artifact provenance](realism.md#native-artifact-provenance-and-showcase-acceptance). |
| Validation | Focused regression and negative cases, affected dependent boundaries, existing required integration and package gates; evidence must match the exact candidate. Reuse unaffected evidence only under the existing identity rules. |
| Documentation | Update the affected row here, applicable capability status, API/help, examples and harness documentation; keep unsupported or unverified behavior explicit. |
| Delivery and handoff | Exact tested package/provenance if affected, compatibility, clean shutdown/recovery, and remaining acceptance limitations. |

Keep the existing testing cadence in [building and validation](building.md#tests).
Use hosted/included checks first and occasional targeted local hardware or
human visual checks where the result depends on a real device or perception.
Do not add a repetitive full local run solely because a checklist is updated.
Existing required gates remain mandatory; a checklist is a dependency and
evidence ledger, not a substitute for execution. Review open items after each
candidate and carry forward unresolved gaps rather than resetting their status.

## Current closure blockers

These are material open items that prevent full product completion:

- **2D:** dedicated runtime systems are present; production editor, Scene Document, Play and package integration remain open.
- **Sky and weather:** runtime and asset foundations are integrated; production authoring, orchestration and device acceptance remain open. The separate experimental weather/celestial workbench is not proof that a player-created project can be authored, bound, edited and persisted manually in Sandbox3D. Initial precipitation now has an exact native editor form, with explicit Apply/Cancel, native save and cold reopen evidence; timeline/clock binding and weather history remain open.

- **Editor workspace:** bundled scalable typography and persisted editor scale
  are implemented; broader desktop usability, long-label presentation, dense
  control layout, and human visual QA remain unresolved.
- **Camera and interaction:** laptop/touchpad navigation and reliable
  cold-start scene-first framing still require direct validation.
- **Cross-subsystem completion:** hierarchy, broader persistence,
  project/external-project workflows, and complete runtime/package coverage
  remain foundations rather than closed product workflows.

## Current matrix

| Capability | Supported scope | Production authority and evidence | Persistence / runtime / package boundary | Status | Current gap or next boundary |
| --- | --- | --- | --- | --- | --- |
| Core runtime and platform | C17 engine/runtime libraries, Windows 64-bit MSVC development and packaging path | `CMakeLists.txt`; public headers under `engine/include/henka/`; core, scene, asset, and runtime tests | `henka`, `henka_runtime`, Sandbox3D, dedicated server, and `henka_tests` are built and exercised | **Available** | Other desktop and mobile platform targets remain planned. |
| OpenGL renderer | Wire, Solid, Material Preview, and Rendered scene views on the supported Windows OpenGL path; scene materials, lights, shadows, IBL, fog, bloom, AO, tone mapping, and bounded temporal presentation | `engine/src/renderer/`; `renderer.h`; shader/material tests; packaged startup, renderer, IBL, and stress validation scripts | Renderer consumes runtime scene/material authority; exact Release packaging and bounded runtime checks cover startup, environment, temporal, texture, terrain, and Audio-adjacent scene use | **Available within supported Windows/OpenGL scope** | Other backends and advanced effects outside this declared scope remain future expansion. Modeling-owned construction and content-quality issues remain with their owning rows. |
| Assets and materials | Bounded OBJ and glTF/GLB import; explicit transactional mesh and file-backed texture reimport; versioned native `.material` save/load/reload; mesh, camera, light, PBR material, texture, asset metadata, material assets, and material instances within documented limits | `engine/src/assets/model_obj.c`, `model_gltf.c`, `material_asset_file.c`, `assets.c`; public `assets.h`; `tests/test_model.c`, `tests/test_assets.c`, external-template material workflow | Imported and native material assets enter scenes through manager-owned identity; native definitions preserve reloadable texture dependencies and stable identity across successful reload; external template exercises the public API and scene refresh path | **In Progress** | Broader automatic reimport/dependency-scale workflows, editor material-library and authoring presentation, texture painting beyond the bounded UV Atlas Paint 64 pixel tile, automatic UV unwrap, and complete external editor/project workflows remain open. |
| Scene and entity core | Stable scene/entity identity, transforms, visibility, interaction, bounds, camera ownership, and scene environment | `engine/src/scene/scene.c`, `camera.c`; `scene.h`, `camera.h`; scene, camera, asset, and authoring tests | Scene state is consumed by editor, Play, renderer, Audio, physics, and Scene Document paths | **Available (unhardened)** | Broader project serialization, hierarchy maturity, and cold-start/user-input evidence remain open. |
| Product-native default scene | Ordinary startup contains a centered editable ground plane, scene camera, scene-owned sky/environment, and no showcase or diagnostic entities; explicit capture modes load reference fixtures | `sandbox3d_create_default_ground_authoring`; `DEFAULT_SCENE_READY`; `CAPTURE_READY_STARTUP`; fixture-scope and packaged startup checks | Startup state is created through the normal authoring path and is available to save/reload and runtime workflows | **Available within startup scope** | Broader default-scene authoring and project lifecycle coverage remains part of Game Authoring maturity. |
| Camera and viewport navigation | Perspective/orthographic camera math, presets, framing, orbit/pan/dolly, follow, world/screen conversion, Compass presentation, and persisted viewport preferences | `engine/src/scene/camera.c`, `camera_follow.c`; camera headers; camera and Compass tests; Sandbox camera tools | Camera state is used by the editor and packaged Sandbox; Scene Document stores the supported authored camera boundary | **Available (unhardened)** | Touchpad/laptop navigation and broader camera rigs, blending, collision, shake, and cinematic workflows remain open. |
| Editor workspace and UI | Docked workspace, panels, detached-window foundation, layout persistence, Scene View, Scene Objects scene-name editing, Object Details with numeric World Transform Inspector, modeling controls, bundled scalable typography, and one persisted 100/125/150/200% editor-scale preference | `engine/src/ui/`; `examples/sandbox3d/editor_layout.c`, `editor_ui_state.c`, `editor_controls.c`; UI/editor tests and Windows interaction scripts | Packaged product workflow exercises the World Transform Inspector on a real Add Cube: disclosure, Position X edit, Game Authoring Apply, pending-edit Revert, and screenshot capture. Matched packaged main-window framebuffer captures at 1280x720 and 1920x1080 across 100%, 125%, 150%, and 200% compare Atkinson Hyperlegible Regular with Noto Sans; both are readable, and Atkinson Hyperlegible Regular is the bundled product default. One metrics authority drives measurement, fitting, layout, and drawing. The packaged detach workflow verifies context font/scale identity and a later engine render-complete while hidden; Win32 `PrintWindow` output is not treated as detached OpenGL visual evidence. Available packaged captures report OS display scale 1/1. | **In Progress** | Broader desktop usability, hierarchy/project workflows, native icon authorship readiness (see [Coding Standard](coding-standard.md#production-editor-icons)), non-100% OS display-scale proof, dense control presentation, and continuing packaged visual QA remain active work. |
| Native modeling and content authoring | Product-native primitives, editable meshes, component selection, topology analysis, bounded transactional vertex/edge/face operations including bounded face-winding flip, bounded compatible interior-triangle edge flip, and transactional batch deletion preserving one renderable face, bounded batch face-corner rip from pairwise-compatible selected surface vertices, connected face-region extrusion, pairwise and multi-chain boundary-edge extrusion, bounded single-sided and pairwise-disjoint compatible interior-edge extrusion, simple connected interior-edge-path extrusion across compatible quad strips, independent simple connected interior-edge-path batch extrusion, bounded three-edge branching interior bevel fans and branching fan-region extrusion, contiguous same-face boundary-edge-chain extrusion, pairwise boundary-vertex extrusion, contiguous same-face boundary-vertex-chain extrusion, batch loose-vertex extrusion, compatible closed interior vertex-fan offset/cap replacement with per-face metadata preservation, pairwise fan-disjoint or connected compatible closed interior vertex-fan batch extrusion, bounded disconnected or full-edge-connected face inset, bounded disconnected or full-edge-connected face bevel, bounded disconnected or full-edge-connected face subdivision, deterministic planar face triangulation for one face or a bounded batch of unique planar faces that may share existing edges or meet at vertices, bounded compatible boundary-edge bridging including equal-length open or closed boundary-edge chains, one or more independent closed boundary-loop fills, uniformly spaced multi-cut across compatible open quad strips and closed rings including pairwise-disjoint, vertex-connected, and compatible face-overlapping intersecting quad-strip networks, bounded pairwise-disjoint, contiguous same-face, and independent multi-chain boundary face-backed edge split, bounded pairwise-disjoint face-backed edge-delete batches, bounded pairwise-disjoint compatible interior-edge-dissolve batches, bounded standalone loose-edge midpoint split and delete batches, UV/material state, explicit edge-seam editing, deterministic all-island UV packing, bounded planar-chart, cylindrical, and spherical/ellipsoidal UV unwrap, bounded OBJ, binary PLY, and binary STL export, and editor preview/apply/cancel paths for the integrated operations | `authoring_mesh.h`, `authoring_modeling.h`, `authoring_topology.h`; `object_authoring_tools.h`; mesh/modeling/topology/UV sources; authoring and visible-modeling tests | HAMS v8 persists loose topology, explicit UV seam state, configured face-corner capacities above the former 32-corner limit, and authored material slots/region bindings; OBJ export covers geometry, face-corner UVs, and standalone line records; binary PLY covers polygons, UVs, region/smooth metadata and hard/seam edge records; binary STL covers oriented facets only; native authoring, evaluated replacement, material promotion, seam editing, all-island packing, disconnected or full-edge-connected face inset/bevel/subdivision, planar face triangulation, bounded batch face-corner rip, boundary-edge bridging, one or more independent closed boundary-loop fills, closed-fan cap replacement, connected or fan-disjoint compatible closed-fan batch extrusion, boundary-edge chain and independent boundary-edge chain extrusion, pairwise-disjoint compatible interior-edge extrusion, compatible interior-edge extrusion, connected interior-edge-path extrusion, independent simple connected interior-edge-path batch extrusion, branching interior bevel fans, branching fan-region extrusion, uniformly spaced quad-strip multi-cut and pairwise-disjoint, vertex-connected, and compatible face-overlapping intersecting quad-strip networks, pairwise-disjoint, contiguous same-face, and independent multi-chain face-backed edge splits, bounded face-backed edge-delete batches, bounded face-winding flip, bounded compatible interior-triangle edge flip, bounded vertex-disjoint face-normal translation, bounded planar face triangulation batches that may share existing edges or meet at vertices, transactional selected-face deletion, bounded compatible interior-edge-dissolve batches, and standalone loose-edge midpoint split and delete batches use the shared source/history boundary; the integrated operations have mesh-level and routed transactional coverage with Sandbox preview/apply/cancel/undo/redo routing | **Available** | Mixed, cyclic, overlapping, or unsupported connected interior fan/edge sets, overlapping or generalized seam-rip workflows, vertex-only, ambiguous multi-edge, or otherwise unsupported batch bevel, subdivision, or triangulation selections, branching bevel or extrusion domains beyond the supported three-edge valence-three fan, generalized interior surface-connected vertex/edge extrusion beyond the supported open-fan, connected or fan-disjoint closed-fan, pairwise-disjoint compatible interior-edge, compatible single-sided interior-edge, and independent simple connected interior-edge-path batch domains, generalized branching edge-bridge or split workflows beyond the bounded pairwise-disjoint, same-face boundary-chain, independent multi-chain face-backed, and standalone loose-edge split/delete domains, general branching, consumed-seed, duplicate-traversal, and otherwise ambiguous loop-cut networks beyond the bounded compatible intersecting quad-strip domain, broader automatic UV unwrap beyond bounded planar-chart, cylindrical side-surface, and spherical/ellipsoidal surface projections, texture painting beyond the bounded UV Atlas Paint 64 pixel tile, rigging, animation authoring, source export beyond the documented OBJ/PLY/STL contracts, individual editor export and independent PLY/STL reader acceptance, and production-quality arbitrary asset authoring remain outside this bounded foundational scope. |
| Scene Document and Game Authoring | Registered scene objects, persistent scene-level name, authored transforms/identity/visibility/interaction, bounded renderer/material values, direct lighting/fog/environment, value-owned local lights and reflection probes, Audio, Physics including sphere/axis-aligned-box/upright-capsule/oriented-box configuration, behavior attachments, Play mapping, manifest-selected startup scenes, transactional saved-scene relocation and atomic saved-scene duplication and confirmed deletion of an inactive non-startup scene, prefab-instance provenance and explicit non-root local-transform override metadata, and HSCN v28/v29/v30/v31/v32/v33/v34/v35/v36/v37/v38 `.hscene` persistence with v1-v38 read support (v1-v16 names default to `Untitled Scene`; pre-v18 clouds are disabled; pre-v19 Moon is fully illuminated; pre-v20 sprites are absent; pre-v21 tile-layer references are absent; pre-v22 tileset references are absent; pre-v23 player bindings are absent; pre-v24 camera profiles, parallax/repetition and 2D lighting are absent; pre-v25 particle emitters are absent; pre-v26 independent sprite animation bindings are absent; pre-v27 authored physics-world references and independent controller bindings are absent) | `scene_document.h`, `scene_document.c`; `scene_document_bridge.c`, `game_authoring.c`, `project_save_transaction.c`, `play_session.c`; Game Authoring and Scene Document tests | Scene rename enters Game Authoring undo/redo; saved-document comparison, Terrain dirty state, and pending startup-scene settings feed one Save/Discard/Cancel transition authority for New/Open/Reload/Close; Save proceeds only after persistence succeeds, Cancel retains the active document, and invalid Open preserves it; `henka.project` selects one confined startup `.hscene`; the Open Scene Startup action stages that setting without replacing the active document, Save commits it, and Discard/Cancel preserve the transition contract; Move Scene rejects occupied destinations, updates startup selection transactionally, preserves active draft state, and restores exact source/manifest bytes after replacement failure; Duplicate Scene copies a saved scene to an unused path while preserving the active scene, manifest, and draft; Delete Scene rejects active/startup targets, cancellation is non-mutating, and confirmation removes only the selected file; packaged New/Save As/Open/Move/Duplicate/Delete/Startup/Reload, refreshable paginated `.hscene` catalog filtering and selection, and close Cancel/Save workflows exercise the editor path | **Foundation** | Project-wide unsaved settings, broader scene/project management and organization, complete project serialization, broader component coverage, and end-user Game/Play workflows remain incomplete. |
| Undo/redo and history | Bounded Game Authoring history for scene-name and object/hierarchy transactions; native mesh, material, terrain, and workspace histories remain subsystem-local | `authoring_mesh.c`, `game_authoring.c`, terrain history, workspace persistence; authoring, hierarchy, material, terrain, and editor tests | Supported operations commit through their owning transactional history boundary; Game Authoring undo/redo restores scene names and authored Scene Document objects through the same authority; package-level and cross-owner history is not complete | **Foundation** | Cross-subsystem history, broader editor coverage, and complete project-level history remain open. |
| Scene hierarchy and parenting | Runtime parent/unparent/reparent, keep-local/keep-world transforms, cycle rejection, persisted parent IDs, bounded prefab snapshot hierarchy, parent-first identity-safe Scene Objects projection, explicit Object Details hierarchy controls, and bounded Game Authoring transaction history for hierarchy objects | Scene hierarchy APIs and `scene_document.c`; `examples/sandbox3d/scene_hierarchy_projection.c`, `game_authoring.c`, and `main.c`; physics/controller hierarchy tests | Runtime and Scene Document foundations are connected; the Scene Objects panel and Object Details hierarchy group project and mutate the canonical parent relationship without creating a second hierarchy authority, Game Authoring history replays supported object transactions through the same bridge, and linked physics/controller owners can consume live hierarchy transforms through the explicit pre-step bridge | **In Progress** | Broader subsystem transform propagation, broader project serialization, cross-subsystem/project history, and broader packaged visual proof remain open. |
| Prefabs and reusable scene objects | Bounded `.hprefab` capture/save/load/update, instantiate/under-parent, structural refresh, transform/material overrides, duplicate/detach/unpack, Apply/Revert history, and editor Create/Place/Update From Selected/Apply/Revert/Unpack/Delete workflow | `prefab.h`, `engine/src/core/prefab.c`, `scene_document.h`, `game_authoring.c`, Object Details/Asset Browser, Prefab and Game Authoring regressions | Project-relative Prefab identity/provenance round-trips through HSCN; persisted source-local IDs remain stable across compatible structural refresh; packaged Sandbox public Prefab smoke, packaged Game Authoring source-refresh/save-load/Play-restart smoke, and the external game template exercise public save/load/instantiate/override/duplicate/detach without Sandbox-source dependency | **Available within bounded 3D Prefab scope** | Interaction delegation persists in format 2 with version 1 compatibility. Targeted library and malformed hierarchy tests exercise this contract; native editor and exact package validation remain required for the new behavior. Nested Prefab composition, ambiguous membership-change migration, and cross-project asset relocation resilience remain future expansion beyond this bounded workflow. |
| Terrain and world | Four material layers, height/paint edits, collision patches, normals, bounded LOD, streaming observers, resident CPU/physics/render owners, persistence, and server/client authority | `engine/src/terrain/`; terrain public headers; terrain unit, workflow, process, visual, and server/client tests | Save/reload, streaming, headless/server, and Sandbox Rendered paths are exercised; package visual evidence is bounded | **Foundation** | Four-way corner visual approval, broader-world streaming, background regeneration, and larger-world product workflows remain open. |
| Physics | Bounded current rigid-body v1: fixed-step static, dynamic, and kinematic bodies; sphere, upright capsule, axis-aligned box, plane, bounded heightfield, and bounded static triangle-mesh collision; contacts, impulses, friction, restitution, triggers, raycasts, failure-safe replacement, and persisted authored sphere/axis-aligned-box/capsule/oriented-box configuration | `engine/src/core/physics.c`; `physics.h`; Scene Document bridge; physics, heightfield, triangle-mesh, and Sandbox physics tests; packaged `--physics-smoke-test` | Runtime scene/entity transforms, Terrain collision paths, Scene Document save/load, and Play materialization are connected; the packaged Physics smoke uses six real scene-linked bodies for fixed-step, event, raycast, and reset proof plus bounded heightfield and triangle-mesh contact/raycast production checks | **Available** | Opt-in translational and conservative angular CCD, sampled heightfield sweeps, runtime distance/spring/fixed/hinge/slider constraints, explicit OBB and compound shapes with shape-specific inertia, and bounded contact coupling/manifold/warm-start paths are implemented within the limits documented in [Physics](physics.md). Native Debug/Release regressions cover the registered runtime cases. Runtime joint and compound geometry ownership remains separate from persisted Scene Document; HSCN v32+ supports authored OBBs. General angular resting/rolling, broader swept seam handling and mesh collision, joint/compound persistence and full inspector integration, representative packaged CCD interaction, sustained performance and broader gameplay acceptance remain open. |
| Character Controller | Real dynamic upright capsule body, bounded planar input, acceleration/deceleration, jump queueing, wall sliding, walkable-plane grounding, bounded kinematic-platform inheritance, teleport, Scene Document values, and Play linkage | `character_controller.c`, `character_controller.h`; `test_character_controller.c` and Game Authoring tests | Authored values migrate and apply through Scene Document; live scene/entity synchronization is production-backed | **Foundation** | World-level CCD, thin-wall and slope response, optional bounded step/ground snap, translating support and flat yaw-platform inheritance have registered native coverage. Rotating-edge/tilting/dynamic-surface traversal, time-parameterized moving steps, broader slope response, persisted traversal settings, graphical authoring, and full packaged gameplay proof remain open. |
| Lighting and environment | Scene-owned sky/environment, separate sun where configured, local lights, directional shadows, bounded probes/IBL, and Rendered scene presentation | Scene environment API, `renderer_opengl.c`, lighting/shadow/IBL scripts and renderer tests | Environment settings persist through the supported settings path and are consumed by packaged Rendered startup/reference paths | **In Progress** | Broader lighting authoring, probe/post-processing quality, hardware-portability evidence, and full visual-quality acceptance remain open; historical localized reflection artifacts are retained as regression/history and route to Modeling when reproduced in authored geometry. |
| Scripting and behaviors | Bounded HenkaScript and Lua compilation/adapters, compiler-owned editor tokenization, Scene Document attachments, Play dispatch, state persistence, and cross-language events | `engine/src/scripting/`; scripting public headers; script source/host/runtime/backend/state tests and Sandbox script editor | Attachments and state use the Scene Document/Play boundary; packaged end-user project scripting is not complete | **In Progress** | Broader host APIs, debugger presentation, end-user project workflows, and stable script packaging/versioning remain open. |
| Audio | Runtime WAV/Ogg/MP3/FLAC loading, resident/streamed bounded voices, buses, listener/emitter spatialization, real scene-object ownership, persistence, script bindings, and SDL output boundary | `engine/src/core/audio.c`, decoder, SDL output; `audio.h`; audio, asset, Sandbox runtime, and packaged smoke coverage | Current HSCN v38 writer (v38 with bound HWTK initial weather, v37 with native material-metadata triangle collider and no bound HWTK initial weather, v36 with upper cutoff and no material-metadata triangle collider, v35 with native-source triangle colliders and no upper cutoff, v34 with nondefault descriptors and no native triangle collider, v33 with hinged doors but no custom texture descriptors, v32 with oriented boxes but no hinged doors, v31 with interaction proxies but no oriented boxes, v30 with precipitation but neither oriented boxes nor proxies, v29 with extended local lights alone, v28 without these extensions); Audio emitter fields introduced in v3 and listener in v4; Play, Object Details, asset manager, mixer, and packaged output are connected within the bounded scope | **Available within bounded runtime scope** | Long-form packaged content, effects, occlusion, broader spatial features, and device-thread synchronization remain open. |
| Networking and dedicated server | Renderer-free runtime consumer, fixed ticks, loopback, terrain authority, snapshots, reconnect/late-join selection, persistence, and graceful shutdown | `engine/src/network/`; `network.h`; dedicated-server, terrain, and external-server tests/scripts | External server template and packaged server checks exercise the supported boundary | **Foundation** | Authentication, scale, broader residency orchestration, and multiplayer soak remain open. |
| Packaging and external projects | Windows Sandbox/server packaging, provenance, startup contract, external game/server templates, and bounded public-consumer smoke paths | `package_*`, `check_packaged_*`, external-template scripts; `PACKAGE_INFO.txt` contract; exact-candidate package/test gates | Package records commit/source/config/toolchain/hash; external projects consume public boundaries without Sandbox source | **Foundation** | Broader project/editor serialization, release distribution, platform expansion, and full external authoring workflows remain open. |
| Diagnostics and validation | CTest executable regressions, repository/public-content/integrity gates, package provenance, application-local automation, and visual-evidence capture | `tests/`, `scripts/check_*`, `scripts/test_*`, `scripts/materialize_exact_candidate_windows.ps1`; exact publication validation | Exact candidate can be materialized from Git object state and tested independently; human visual QA remains authoritative for perceptual claims | **Available within Windows validation scope** | More complete semantic visual coverage and broader non-Windows validation remain open. |
| MCP and semantic automation | Current Sandbox MCP/stdio and application-local semantic action scope used for deterministic QA and inspection | `examples/sandbox3d/mcp_server.c`, MCP headers/tests, MCP scripts; [MCP QA harness](mcp-qa-harness.md) | Sixteen advertised tools cover observation, selection, selected-object camera focus, face extrusion, native sculpting, strict mesh simplification, authored radial-profile creation, history, launcher-authorized tracked framebuffer capture/receipt, scoped scene Save/Reload and exit. Camera focus, direct MCP capture/readback and canonical persistence passed actual native Linux editor fixtures, including no-clobber collision recovery, saved topology and dirty reload confirmation. The existing Windows exact package workflow passed capture/persistence. Profile creation remains subject to successor exact gates. | **Foundation** | Track parity with completed applicable production capabilities. Prioritize other applicable authoring/runtime operations needed by real workflows; retain exact capture receipts and canonical scene persistence guards. Do not create a second state authority. |
| 2.5D | Camera presets, orthographic framing/zoom, stable vertical basis, and Sandbox persistence | Camera APIs/tests and Sandbox camera tools | Current camera foundation is usable in the 3D editor | **Foundation** | First-class 2.5D remains deferred until the current general 3D and first-class 2D completion boundaries have closed. |
| 2D | Bounded XY transforms/camera, scene-owned sprite rendering, sparse tile layers and tileset metadata, terrain variants, cardinal tile navigation, fixed-tick animation graphs, swept planar controllers, convex physics/joints, and HSCN v28 planar authoring fields | Public 2D runtime/persistence APIs, sprite renderer, tilemap/navigation/animation/controller/physics targets and registered regression tests | HSCN v28 supports sprite/group/tile/player/controller/camera/parallax/lighting/particle/animation/2D-physics bindings; H2PW v4; preview, workbench, and Play executables remain opt-in | **Foundation** | Integrated standard-editor 2D authoring and normal Game Authoring Play, generalized 2D/3D composition, authored navigation agents and dynamic avoidance, broader production physics/behavior/audio orchestration, and complete visual/external-package acceptance remain open. |
| Animation and character production | Expandable skeletal hierarchy, rest pose and skin binding, transactional weight editing, sparse clips, player sampling and crossfades, numeric and viewport authoring foundations | `skeleton.h`, `skin_binding.h`, `skeletal_animation.h`, `skeletal_player.h`; `tests/test_skeleton.c`, `test_skin_binding.c`, `test_skeletal_animation.c`, `test_skeletal_player.c`, and scene-connected object authoring tests | HSKN binding and separate clip files support explicit save/import; native metadata v7 persists rest rig, current binding, clip slots and explicit gameplay startup through the Scene Document and editable project. The shared Play coordinator supports saved clips and fades; previews retain rest geometry. | **Foundation** | Complete graphical character authoring, unified editing history and asset-library workflows, generalized animation/locomotion, GPU skinning and representative packaged character visual acceptance remain open. |

## Engine feature verification within the completion campaign

The registered regression suites establish their exercised boundaries, not
unqualified production completion. Existing tests must be extended when
implemented features meet at a new production boundary. Missing implementation
is a feature-closure requirement, not an assertion that can be satisfied by
a test fixture alone. Programmatic access to an applicable completed product
capability is reviewed alongside that capability using the active checklist.

The following verification work stays with the owning subsystem in the
existing completion campaign. Source additions in this candidate require
exact native execution before they become passing evidence.

| Feature boundary | Existing executable coverage | Remaining integration or acceptance |
| --- | --- | --- |
| Native modeling and material editing | `tests/test_authoring_mesh.c`, `test_authoring_modifiers.c`, `test_authoring_sculpt.c`, `test_authoring_uv_auto.c`, `test_sandbox3d_object_authoring.c`, visible modeling script; mixed sculpt/array/region/UV/history/HAMS regression added | Repeated visible operations, current-frame topology selection after a transaction, real authored geometry and visual result; broader unsupported topology remains a feature gap |
| Character creation and animation | Skeleton, skin, skeletal clip/player tests; existing scene-connected painting and preview tests; persisted high-index binding with two separately loaded clips, crossfade, rest-mesh preservation and cancellation regression added | Complete graphical rig/weight/clip editing and standard project/Play/package acceptance |
| 3D physics and controllers | `tests/test_physics.c`, `test_character_controller.c`, terrain collision and scene-linked tests; coupled support/joint regression checks every tick after settlement in discrete and CCD modes | Representative mixed-shape and controller scene, sustained larger contact sets, visual Play and profiling |
| 2D gameplay | Controller/scene, sprite, animation, tile and physics world/checkpoint tests; one fixed-tick scene now exercises controller wall contact, motion-driven animation, follow camera, canonical sprite picking and reversal | Integrated ordinary editor and Play/package workflow with tile collisions, animation, lighting, scene save/reopen and behavior |
| Scene, hierarchy, prefabs and persistence | Scene Document, Game Authoring, hierarchy, prefab, project manifest and Play tests; native package startup and saved-scene/prefab smoke workflows | Save/reopen and Play/Stop equivalence across supported authored component owners, including newly integrated owners; interrupted publication and recovery |
| Rendering, lighting, sky, weather and terrain | Renderer state/failure, physically based shading reference, celestial/weather, terrain render/streaming/workflow and physics tests | Moving-camera environment and time/weather transitions with terrain residency and combined visual effects; human visual review where perceptual quality is claimed |
| Assets, audio, scripting and networking | Model/asset import and reload, audio asset/output, script host/backend/state, network codec, dedicated server and terrain process tests | Mixed dependency reload, sustained moving audio sources, behavior interactions and multiplayer reconnection under loss/latency for supported runtime paths |
| Resource ownership and scalability | Allocation denial, revision exhaustion, rollback, large-capacity fixtures, runtime sanitizer and physics benchmarks | Measured combined workloads and equivalence across adaptive acceleration/fallback paths; no production capacity quota introduced by a finite test fixture |

Native API regressions do not replace visible editor acceptance; successful
editor telemetry does not replace observed geometry, framebuffer or
persistence assertions. Keep the completion status bounded to the actual
implemented and validated path. The visible topology navigation regression
must consume completed Details-layout records, reject hidden or stale rows,
and still require the product's real selection-mode and presentation
transition. It must not bypass the product's controls.

The Native modeling row's bounded boundary-fill scope includes one or more
independent simple closed boundary loops. Shared, branched, mixed, duplicate,
invalid, and capacity-insufficient selections fail without partial publication.

The Native modeling row's bounded Edge Extrude scope also includes one
compatible closed interior edge cycle when the complete cycle either exactly
encloses one source face or separates a unique smaller connected face region.
The selected cycle must be connected, degree-two at every selected vertex, and
made of compatible two-face edges. Equal-sized, non-separating, and otherwise
ambiguous cyclic domains remain outside that declared boundary and fail closed.

The same bounded Edge Extrude scope includes a complete closed interior edge
fan when every selected edge shares one interior vertex, all of that vertex's
incident edges are selected, and the selected edges bound one compatible quad
face fan. Incomplete or ambiguous branching fans fail closed.

The Native modeling row's bounded split/delete scope includes the face-backed
boundary/interior edge split, its pairwise-disjoint batch form, and the
standalone loose-edge midpoint split and pairwise-disjoint split/delete batch
forms, plus pairwise-disjoint face-backed edge-delete batches. All use candidate validation and routed
Sandbox history; broader branching and ambiguous split domains remain outside
that declared scope.

The same bounded loose-component boundary includes standalone loose-edge
extrusion for one or a pairwise-disjoint batch, with routed Preview, Apply,
Cancel, Undo, and Redo coverage.

The Sandbox face-normal operator supports one or a bounded vertex-disjoint
face selection. Shared-vertex selections fail during Preview so the result is
independent of face iteration order and the live mesh remains unchanged.

The Sandbox triangulation operator supports one or a bounded selection of
unique planar faces, including faces that share an existing edge or meet at a
vertex. Duplicate, non-planar, invalid, and capacity-invalid selections fail
during Preview without changing the live mesh.

The Sandbox inset and bevel operators support one or a bounded disconnected or
full-edge-connected simple planar face selection. Vertex-only contact,
ambiguous multi-edge sharing, duplicate, invalid, and capacity-invalid
selections fail during Preview without changing the live mesh.

## Renderer completion ledger

This ledger makes the supported renderer boundary explicit without creating a
second roadmap. It covers the current Windows OpenGL backend only. Vulkan,
Direct3D, Metal, mobile backends, and advanced effects outside the listed
scope are future expansion and do not change the status of this boundary.

| Renderer area | Supported scope | Production evidence | Status | Remaining closure condition |
| --- | --- | --- | --- | --- |
| View modes and viewport presentation | Wire, Solid, Material Preview, and Rendered Scene View policies with bounded viewport resize | `engine/include/henka/renderer.h`; `engine/src/renderer/renderer.c`; `renderer_opengl.c`; packaged startup and viewport validation | **Available** | Direct laptop/touchpad navigation and broader editor presentation remain outside this row. |
| Geometry submission and draw state | Runtime scene meshes, indexed parts, depth/cull/blend state, scene viewport targets, and terrain draw submission | `renderer_opengl.c`; mesh/renderer tests; packaged Sandbox startup and scene rendering | **Available within OpenGL scope** | Broader geometry-quality and modeling claims remain owned by the authoring/assets rows. |
| PBR material evaluation | Bounded base color, metallic/roughness, normal, occlusion, emission, transmission, clearcoat, sheen, and subsurface inputs in the Rendered path | `assets/shaders/basic_lit.frag`; shader contracts and material tests; packaged material/reference paths; post-texture dielectric transmission partition verified by native directional, local and environment light tests | **Available within bounded Rendered evaluation scope** | Material authoring, texture generation quality, and broader probe/post-processing workflows remain with Assets/Materials and later expansion rows. |
| Direct lighting and shadows | Scene directional, local spot, point, and bounded near/cascade shadow paths with PCF and contact response | `basic_lit.frag`; `renderer_opengl.c`; shadow tests and packaged shadow evidence | **Available within bounded scope** | Broader lighting authoring and visual-quality expansion remain open; the repaired near-directional regression must remain protected. |
| Environment, IBL, and reflection probes | Scene sky/environment, HDR conversion, irradiance, prefiltered specular, BRDF LUT, local probes and blending, procedural clouds, live IBL, approximate solar/lunar light, phase and shared stars | `henka_opengl_build_ibl_resources`; OpenGL sky/probe paths; IBL/probe/sky tests, main-view history ownership across probe publication, and diagnostic captures | **Available within bounded Windows/OpenGL scope** | Advanced sky authoring, clock and weather track binding, star orientation, calibrated scattering, probe-grid authoring, representative GPU timing and other backends remain open. |
| Post-processing and reconstruction | HDR target, bloom, tone mapping, AO, SSGI, SSR, motion/reactive inputs, temporal history, and bounded fallback behavior | `henka_opengl_present_hdr`; embedded post shaders; post-effect tests and diagnostics | **Available within bounded packaged OpenGL scope** | Advanced reconstruction, broader effect authoring, and cross-backend presentation remain future expansion. |
| Texture, color, and sampling | Bounded OpenGL texture formats, color-space descriptors, mip/filter/wrap state, anisotropy, and material texture binding | `engine/include/henka/texture.h`; `texture.c`; OpenGL texture upload path; texture/material tests | **Available within bounded texture scope** | High-resolution residency, broader compressed-format coverage, and material-detail quality remain open expansions. |
| Renderer resource lifetime and resize | Transactional IBL/HDR/bloom/temporal/probe target creation, failure fallback, deletion, memory accounting, and viewport-driven recreation | `renderer_opengl.c`; renderer diagnostics; resize, failure, probe, and package smoke coverage | **Available within bounded OpenGL scope** | Longer-duration soak and device-loss recovery remain broader platform-hardening work. |
| Editor and authoring integration | Scene View shading controls, runtime scene/material authority, and renderer diagnostics used by the editor | `examples/sandbox3d/main.c`; editor/authoring bridge; packaged interaction scripts | **Available within renderer-integration scope** | Selection/topology presentation, desktop readability, and direct modeling authoring remain Modeling/UI work. |
| Persistence, Play, and package boundary | Renderer-owned scene/material/environment/render-settings/local-light/reflection-probe state and authored Physics configuration consumed through Scene Document, Play, exact package provenance, and bounded external runtime smoke | Scene Document/Game Authoring paths; HSCN v28/v29/v30/v31/v32/v33/v34/v35/v36/v37/v38 persistence tests; package/provenance scripts; hosted Windows package jobs | **Available within bounded renderer-state/package scope** | Broader project/editor serialization, complete end-user Game/Play workflows, and external-project visual acceptance remain with their owning capabilities. Human visual acceptance of the packaged renderer references remains a separate perceptual gate. |

The ledger is intentionally evidence-based: source implementation, shader
contracts, unit tests, or reference fixtures alone do not close a user-facing
renderer area when packaged behavior or human visual inspection remains part
of the declared scope.

The bounded Modeling / Content Authoring scope also includes selected-vertex
Smooth Vertices / Relax through the native core, direct-object route, shared
Preview/Cancel/Apply operator, and undo/redo path. Boundary-constrained,
curvature-preserving, sculpting, and broader non-destructive smoothing remain
outside that declared scope.

## Completion interpretation

The matrix separates a real production foundation from a completed user-facing
workflow. A public API, a test-only path, a fixture, or a documentation claim
does not close a row by itself. A row moves to **Available** only when its
declared scope is connected through the relevant runtime, editor, persistence,
packaging, and executable-validation boundaries. Visual and interaction claims
also require human review when automated checks cannot establish perceptual
quality.

The Giraffe and Rocket remain repository-owned deterministic regression and
reference fixtures. They are not ordinary startup content and do not establish
arbitrary user production-asset authoring coverage. The normal startup contract
is the product-native ground/camera/environment scene described above.

This matrix should be updated with the owning capability documentation whenever
a row's supported scope or evidence boundary changes.

## Historical implementation and verification records

The sections below preserve the implementation milestones and their then-current
scope, limitations, and validation provenance. They are not a second current
capability matrix: an earlier "staged" or "native execution pending" description
refers to the milestone's original acceptance boundary. Review the current rows
above and the owning live documentation for present support and remaining gaps.

The December 31, 2026 integrated [Windows CI baseline](https://github.com/bconnell/HenkaEngine/actions/runs/52994512602)
(merged source `6c004ecab7df09302c07d17c21f385e097428e2d`) passed all 251 registered
Debug tests, Release and sanitizer gates, packaged modeling, runtime smoke and
external project validation, with exact Windows package attestation. Registered
physics/controller, native mesh/UV/sculpt/morph, scene/persistence, material,
skinning/animation, terrain, weather/sky, camera, and MCP tests executed on that
baseline. This does not establish unexercised graphical workflows, arbitrary
asset authoring, human visual quality, physical GPU timing or future capability
completion. The historical records remain evidence only within their exact
original scope.

### Staged production primitive expansion

Native editable grid, hollow tube, torus and upright capsule constructors use shared stable vertices, bounded descriptor capacities, real polygon topology and per-corner UVs. Grid dimensions and subdivisions, tube inner/outer radius and height, torus major/minor radius and both ring resolutions, and capsule radius, cylindrical height and hemisphere resolution are independently configurable through the public API. The three closed primitives preserve manifold connectivity; tube caps are flat with explicit hard edges, and parametric UV discontinuities retain explicit seams. The Scene Objects panel exposes all four through the native asset controller, with existing HAMS and manifest persistence. Existing primitive kind values are unchanged; new values extend the manifest vocabulary and older readers may reject new kinds. Regression sources cover exact topology counts, winding, UV ranges, bounds, invalid dimensions and capacities, scene creation, asset save and reload. Native execution and visual acceptance remain pending.

### Staged native modifier evaluation and authoring

The public modifier evaluator processes a caller supplied descriptor span against an immutable source. The inline editor recipe still holds sixteen entries. Mirror reflects positions and reverses face/UV winding, with an optional exact-plane one-sided weld; Array repeats the entire source including loose edges with a configurable local translation and checks the total against the source mesh capacity and the serialized 32 bit count. Shear, taper, twist and bend operate on local axial coordinates. Nonlinear deformation requires triangular faces; an inverted taper, unsafe bend, collapsed edges, invalid geometry or insufficient capacity rejects the entire evaluation. Existing component IDs, material-region/slot authority, edge metadata and corner UVs survive; added components receive fresh IDs. The collapsible Details modifier panel builds an ordered transient descriptor list scoped to the selected source revision, then uses the existing renderer/bounds/physics preview transaction. Apply bakes the result into one undoable native source edit, and Cancel preserves the original source. Stored recipes are available through explicit save/load; continuous evaluation after bake is outside this scope. Boolean, broader welding, arbitrary nonlinear polygon handling and persistent modifier-stack authoring remain open; staged subdivision and planar solidify are described below. Regression sources cover topology, welded reflection, ordered repetition, deformation, capacity rejection, preview ownership, cancel, apply and undo/redo. Native execution and visual acceptance pending.

### Staged surface modifier expansion

The ordered native modifier evaluator now includes whole-mesh triangulation, one-level Catmull-Clark subdivision with adjustable linear-to-smooth interpolation, and positive thickness generation for valid coplanar open manifold sheets. Subdivision creates shared face/edge points, retains original vertex identities, generates fresh edge/face identities, respects explicit hard creases and boundary rules, interpolates face-corner UVs, and preserves material regions and split-edge seam flags. A union-find over face corners verifies connected vertex fans, reciprocal edge incidence and consistent winding before topology-changing surface operations. Solidify generates an oppositely wound back surface and bridges all real boundary loops, including holes, with hard side walls and corner UVs. Closed or noncoplanar shells, loose components, disconnected vertex fans and capacity-invalid outputs fail without source publication. The algorithm assumes geometrically valid, non-self-intersecting source polygons and does not certify arbitrary global self-intersection or curved-shell offsets. The existing editor modifier panel exposes all three additions; triangulation can precede nonlinear deformation in one stack. Regression sources cover cube counts and analytic vertex positions, hard creases, open-grid boundary rules, bow-tie rejection, a sheet with a hole, closed shell rejection and triangulate/twist composition. Native execution, performance, graphical acceptance and persistent live stack storage remain pending.

### Staged orthogonal Boolean modeling

Union, difference and intersection operate on a closed, consistently wound rectangular-face solid and an axis-aligned box cutter. Coordinate compression uses exact source and cutter float coordinates, not sampled voxels. Directed source boundary tiles certify occupancy on all three axes before candidate mutation; the output is rebuilt with shared grid vertices and checked for closed connected vertex fans. Cut material region is configurable through the public API; surviving source regions and interpolated rectangular corner UVs are preserved. New faces are flat with conservative explicit hard edges and seams. All output component IDs are fresh; mesh lineage and material bindings remain intact. The native modifier panel accepts independent comma-separated center and half extents. Capacity is bounded by 33 coordinates per axis, 4096 source faces, 262144 raster visits and the existing mesh descriptor. Empty, nonmanifold, slanted, curved and unsupported source geometry fails closed. Regression source covers analytic volume, through holes, cavities, material regions and point-touch rejection. Arbitrary mesh-to-mesh CSG, coplanar face simplification, live stack persistence and native/visual acceptance remain open.

### Staged persistent modifier recipes

Native authoring objects own reusable ordered modifier definitions independently of their baked source mesh. Store Recipe and Load Recipe in the Details panel explicitly transfer the editable list to/from that object. Save Asset writes the recipe inside the existing revisioned asset manifest (v6; v5 reads with an empty recipe). The public codec uses versioned, fixed-width hexadecimal binary32 fields, bounded counts, validated types/axes/parameters and caller-owned settings; malformed records do not publish a partially decoded recipe. The enclosing asset manifest retains atomic publication, and reload does not apply a recipe implicitly. Recipes remain reusable after geometry edits; evaluation is explicit and can reject incompatible source topology. This is persisted non-destructive authoring intent, not a continuously evaluated render modifier dependency graph, per-operation recipe history, or complete scene-document persistence. Regression sources cover exact finite float and unsigned material-region round trips, disabled entries, malformed input and four asset save/reload paths. Native modifier codec and scene-bridge regression suites pass in Windows Debug and Release; individual graphical acceptance remains outstanding.

### Staged automatic UV atlas authoring

Automatic unwrap creates orthonormal convex surface charts, joining compatible coplanar connected faces only when their projected interiors do not overlap. Explicit seams, hard edges, material boundaries and incompatible winding remain chart boundaries. Other convex faces receive separate charts, including projected nonplanar faces. A deterministic shelf pack uses a common projected texel-density scale and positive atlas padding (at least 1e-6); the final binary32 UV representation is checked for collapse and intra-chart overlap before publication. Limits: 4096 faces, 32768 corners, 64 corners per face, bounded projection/overlap work. Concave faces must first be triangulated, and no conformal/least-squares organic unwrap is claimed. The shared UV operator provides Preview/Apply/Cancel, native history and existing corner UV persistence. A collapsible Details UV Atlas displays actual committed or preview UVs, clips lines to the unit tile, highlights selected faces and seams, and supports canonical face picking on committed meshes. The display falls back explicitly to selected-face-only above 2048 lines. Regression sources cover coplanar charts, cube atlas density and seams, determinism, curved convex surfaces, malformed geometry/padding rejection, and real preview/undo/redo. Native execution and graphical usability acceptance remain pending; full interactive UV component manipulation remains open.

### Staged affine UV editing

The existing native UV atlas now exposes transactional island translations in both axes, 15-degree rotation in both directions, axis mirroring, and incremental uniform scaling. Selected-face rotation and mirroring are also available. The public affine operation supports independent axis scales, rotation in radians, an explicit pivot, and translation. The panel uses the unit tile center pivot. Island membership is captured from the original corner UV and explicit seam relationships, not re-evaluated during the edit. The existing modeling session owns preview, apply, cancel and history; no secondary UV state is persisted. Finite-range validation rejects out-of-range results before publication. Mesh and scene-connected regression sources cover exact rotation/translation, face-only mirroring, unchanged adjacent UVs, overflow rollback and undo/redo. Numeric face/island transforms, corner/edge selection and captured UV dragging with preview on release extend this workflow. Individual graphical acceptance remains outstanding.

### Staged native sculpt strokes

The runtime evaluates ordered radial dabs on polygonal authoring surfaces. Twelve native
brush modes share an immutable per-dab position/normal/neighbor snapshot, compact radial
falloff, optional feature protection, existing topology/UV/material identity and private
candidate validation against collapse/inversion. Local-origin X/Y/Z symmetry evaluates
nearest reflected brush images together, blends exact ties, preserves exact seam planes
and reflects twist handedness. Selected mirror partners sharing an exact spatial orbit
produce one dab; viewport capture retains the same axes for the live preview. The
interactive frame allowance accounts for live topology and reflected vertex comparisons;
caller-sized offline strokes are not capped by that allowance or the legacy 64-dab
constant. The editor uses the existing render/physics preview, Apply/Cancel and undo/redo,
including reusable morph geometry export. No new persistent brush format is introduced.
General remeshing, dynamic topology and broad individual visual/usability acceptance
remain open. Windows integrated candidate and package evidence remain required for this
symmetry extension.

### Staged native procedural vegetation

The native authoring API provides seeded tree and grass constructors. Trees contain individually closed tapered trunk and branch shells and low polygon crown lobes, with separate wood and foliage material regions. Grass uses closed, tapered and bent blade shells. Both now produce quad-sided editable topology with quad-dominant planar caps (odd counts may retain a real closing triangle), face-corner UVs, explicit seam and cap-edge markings, and reject invalid dimensions, excessive counts, insufficient capacities and degenerate output. Tree parameters require at least one branch and four radial segments; grass requires at least one blade. Requests are admitted using checked exact vertex, edge, face and scratch requirements, the supplied mesh descriptor, allocation success and geometry validity, rather than fixed branch, radial-segment or blade count ceilings. Repeated identical parameters and seed are intended to reproduce the same mesh within the same build. Native editor Tree and Grass actions use bounded defaults and a stable part-name-derived seed. The asset manifest stores the new kind and baked HAMS mesh; it does not store a live regeneration recipe. Older readers may reject the new kinds. Intersecting shells are not Boolean unions. Automatic texturing, species simulation, wind, terrain scattering and collision generation are not provided. Regression sources cover topology, UVs, seeds, failure cases and native asset save/reload. Earlier triangular vegetation passed Windows Debug and Release. The quad-topology correction requires its own exact hosted validation; existing baked assets retain their stored topology.

### Staged live modifier preview editing

Ordered modifier recipes now have validated insert, replace, remove and move operations. The Details modifier list supports per-entry enable/disable, reorder, remove and replacement from the parameter form, including while a modifier preview is active. The bridge records the exact descriptors associated with the visible candidate. Each accepted live edit evaluates the original committed source, not the preceding preview. Candidate mesh/render evaluation precedes scene replacement; failed evaluation or publication preserves the preceding preview and its cancellation baseline. Successful refreshes replace the visible candidate without changing source geometry, stored recipe or undo history. Cancel restores original geometry and bounds; Apply bakes once through the existing history transaction. The UI does not bake an empty or entirely disabled stack. Stored recipe loading is supported during preview; explicit Store Recipe remains available after cancel. Tests are authored for order-dependent evaluation, failure preservation, recipe mutations, unrelated preview isolation, revision exhaustion and cancellation. This is live editing of an explicit preview, not a persistent modifier dependency graph continuously evaluated during arbitrary source editing or scene load. Native modifier recipe and scene-bridge preview regressions pass in Windows Debug and Release; individual graphical acceptance remains outstanding.

### Staged harmonic curved-chart UV unwrap

The selected-face UV workflow can unwrap a connected triangular disk across non-hard, non-seam edges within the same material region, ignoring old implicit UV discontinuities. A face-corner union-find constructs cut-topology vertices, retaining distinct sides of explicit cuts. The solver requires consistently wound glued edges, a simple chart edge graph, disk Euler characteristic and one directed boundary cycle. Boundary arclength is mapped to a padded circle; interior UVs converge using uniform positive graph weights and bounded Jacobi iteration. Limits are 1,024 chart faces and 4,096 iterations, followed by pairwise triangle intersection and positive-winding checks at the actual stored float UV coordinates. The selected chart is published transactionally, with explicit seams at its shared boundary; other charts remain unchanged. Closed, multiply bounded, unsupported, nonconvergent or folded charts are rejected. This is harmonic disk parameterization, not least-squares conformal mapping, automatic seam cutting, global density optimization or whole-atlas repacking. The atlas now offers Unwrap Curved Chart and nearby Apply/Cancel using the shared modeling session. Its measured controls remain reserved when the canvas scrolls out of view. Analytic curved disk, seam boundary, determinism, closed surface rejection and scene-history regression sources are authored. Native harmonic UV runtime regressions pass in Windows Debug and Release; individual visual and representative performance acceptance remain outstanding.

### Staged UV corner and edge authoring

The native atlas has face, UV corner and UV edge picking modes. Component picks remain subordinate to the canonical selected face, and are invalidated on object or geometry revision changes. Deterministic nearest-component picking prefers the selected face on coincident UVs; selected components are highlighted. Welded movement follows the connected face-corner fan only across shared edges with both UV endpoints continuous and no explicit seam. Each welded fan receives one identical stored target, preventing independent rounding from creating unintended seams. Split movement changes only the chosen corner or edge endpoints and explicitly marks affected shared edges as seams. The bounded runtime visits at most 4,096 faces per endpoint and accepts at most 4,096 corners per visited face. Exact finite U/V offsets use the existing preview, Apply/Cancel, mesh history and HAMS UV persistence path. Coordinates may leave the unit tile. The atlas provides nearby acceptance controls and clips component display to the tile. Regression sources cover continuous and discontinuous UV fans, near-equal UVs, explicit splitting, atomic overflow rollback and scene-connected preview/history. Pointer dragging and numeric movement use the same preview path. Multi-component selection, general stitching and topology editing remain outside this scope. Native UV component and scene-bridge regressions pass in Windows Debug and Release; individual graphical acceptance remains outstanding.

### Staged 3D skeletal hierarchy

The headless runtime now contains an expandable ordered rigid skeletal hierarchy, transactional joint append/replace/tail removal, local pose evaluation, inverse bind skin palettes and a versioned exact rest-pose settings/file codec. The skeletal authority is distinct from sprite animation and no longer has a fixed joint-count quota. Native regressions are authored in `henka_skeleton_tests`; see [character authoring](character-authoring.md). Scene/asset-manager integration, character editor, binding, skeletal animation and native execution/graphical acceptance remain outstanding. The production character row is not complete.

## Rest binding, normalized weights and pose previews

The headless runtime now exports `henka/skin_binding.h`. A binding owns a private authoring-mesh clone, an exact ordered skeleton snapshot and one bounded influence record per physical vertex slot. Callers address vertices by stable logical ID; the snapshot never changes its topology. Automatic binding selects the nearest one to four rest-space bone segments and normalizes inverse squared distance weights, with equal weighting for exact zero-distance ties and deterministic bone-index tie breaking. Explicit weight replacement rejects duplicate, unknown, negative, zero or nonfinite influences and normalizes accepted records. A rest-space smoothstep brush targets an active joint weight, redistributing remaining weight and pruning the least significant influence deterministically. Removing a sole influence without an alternate is a no-op. Every brush dab is transactional.

CPU linear blend deformation uses the pose's inverse bind palette and immutable rest source, not an earlier posed mesh. The output preserves topology, vertex identity, material regions and UVs; normal/tangent reconstruction uses the existing authoring evaluator. The null pose returns an exact rest clone. Finite mesh geometry is required, but global collision, triangle folding and deforming concave polygon correctness are not guaranteed by the skinning kernel.

The Sandbox authoring object owns a session rig and skin binding. While bound, rest-rig edits are explicitly rejected. Successful geometry publications invalidate binding freshness by revision without silently deleting painted weights. A stale binding requires explicit unbind/rebind. Only current bindings may be painted or posed. Skin preview refresh uses the existing transactional mesh/render/bounds path, retains the last valid pose on failure and restores the rest scene on cancel. Generic preview replacement or baking a skin pose through the generic commit path is rejected. This is a CPU authoring preview, not animated scene/Play or GPU skinning. Binding/rig draft are authoring-session-owned, not yet serialized in the native asset manifest. Interactive controls and reusable skin weight persistence remain separate work.

Regression sources cover analytic automatic weights, two-joint deformation, immutable snapshot isolation, weight normalization and pruning, explicit rejection and overflow, and scene-connected pose preview rollback and geometry revision invalidation. Native execution and visual acceptance remain pending.

## Sparse skeletal animation clips

The native headless clip owner stores an exact validated rest skeleton and expandable sparse local transform keys sorted by bone index and millisecond tick. Keys can be inserted, replaced, deleted or moved; moving onto an occupied time and shortening duration below an existing key are rejected. Unkeyed tracks evaluate to rest; tracks hold their nearest endpoint outside their keyed interval. Step and linear/shortest-arc quaternion interpolation are supported. Sampling clamps, loops, or ping-pongs a 64-bit elapsed tick without period overflow; loop endpoints are not implicitly interpolated. The pose mixer supports alias-safe local crossfades and optional per-bone weights. Rig comparison checks ordered names, parents, bone lengths and rest transforms, rather than only bone count.

The native version 1 clip file embeds its complete rest skeleton through the skeleton settings authority, plus ordered key records encoded as fixed-width binary32 hexadecimal fields. Loading rejects duplicate/out-of-order keys, malformed records and over-limit counts before returning an owned candidate. Saves use the existing atomic settings publication path. Trusted caller-selected paths are required. Tests cover interpolation, endpoint semantics, 64-bit clock boundaries, retiming, masked blend, capacity and actual file save/load with malformed duplicate rejection. Native execution is pending. A clip can be sampled into the pose consumed by the existing CPU skin preview; timeline UI, playback lifecycle, scene persistence and Play materialization are not completed by this slice.

## Native Rig & Skin controls

Object Details now has a Rig & Skin disclosure for the existing selected native authoring object. The form exposes bounded numeric joint names, earlier parent indices or root, positive length, local XYZ and unit quaternion XYZW. Bone navigation loads the selected joint; append, replace and remove-last publish only validated drafts. Auto Bind creates at most four influences per rest vertex. Bound hierarchies are locked; unbind requires a second explicit discard confirmation. Invalid geometry revisions keep stale weights but refuse painting and posing. Selected-vertex weight inspection displays the actual normalized influences and the radial brush controls target the selected joint. Joint preview edits operate on the last visible pose or rest pose, preserve other joints, reset a joint to rest, and cancel back to the committed rest render. Generic Apply controls exclude skin previews. Form ownership is scoped to the selected object and revision and reset on unregister and selection change.

This is numeric native authoring with actual CPU-deformed mesh preview, not viewport bone gizmos or freehand/heatmap weight painting. Rig and binding data remain session-owned, with no asset manifest persistence or rig/weight undo stack yet. The scene-connected regression covers authored weight changes, posed vertex movement, painting lock during pose preview and source restoration. Native build and screenshot acceptance remain pending.

## Deterministic skeletal player and crossfades

The headless skeletal player is a copyable cursor borrowing immutable, caller-owned clips. It starts, seeks, pauses, resumes, advances and crossfades between clips with exactly compatible ordered rest rigs. Clamp playback pauses at its last endpoint, while loop and ping-pong use bounded canonical phase arithmetic; even UINT64_MAX elapsed ticks cannot overflow the phase or fade clocks. A positive-duration transition advances both clocks and blends local poses, then adopts the incoming clip when the fade completes. Paused fades do not advance; nested transitions and seeking during a fade are rejected. The caller must keep both clips alive and unchanged while referenced. The cursor itself owns no heap storage; sampling reuses a correctly sized initialized output, and crossfades directly combine two sparse track streams without allocating intermediate poses.

The native object authoring bridge samples clips or players only for a current skin binding with the exact rest rig. Advancing a player evaluates a copy of its cursor and publishes the visible skin preview first; if evaluation or render publication fails, the previous cursor and last valid visible geometry remain. Native regressions include analytic sampling and crossfades, wrong-rig rejection, extreme clock values, visible animated vertex movement, scene revision exhaustion and cancellation back to rest. Native build and execution remain pending. This is a preview bridge, not a Scene Document animation component, automatic editor timeline, Play integration, or animation state graph.

## Native animation timeline and clip draft ownership

Each native authoring object can own one skeletal clip draft. The draft retains the exact rest rig; incompatible rig changes are rejected until the clip is explicitly discarded. Key recording captures the selected joint's actual last visible pose, or its rest value when no pose preview is active, at the entered tick. Key insertion/replacement, retiming, duration changes and deletion use the native clip authority and reset an obsolete playback cursor. Mutation is rejected during active playback. Cancellation restores rest geometry and clears the cursor without deleting the clip. Destroy releases the owned clip; no draft silently replaces another.

The native Animation Clip panel exposes a selected-bone timeline ruler, key-location marks (128 display buckets; exact key timestamps remain in the numeric field), click-to-seek, previous/next key navigation, linear/step key recording, retiming, duration controls and clamp/loop/ping-pong playback. The selected object advances using bounded frame delta seconds with fractional millisecond retention. Nonselected registered objects and Play-locked authoring objects pause; invalid delta or failed publication pauses the editor cursor with a status message. Frame publication remains transactional and uses CPU mesh cloning and the existing render/bounds preview path, not GPU skinning; no real-time performance guarantee is established. Numeric joint editing is blocked during active playback.

Clip save/load uses explicit named files under the engine user-data animations directory, through the existing confined relative path and atomic settings owners. Saving may replace the explicitly named file; loading requires an empty draft and an exactly matching rest rig. Discarding a draft requires a second confirmation and never deletes the saved file. This is not yet the native scene/asset manifest, persistent skin binding or an animation asset browser. The timeline exposes one clip at a time; the runtime crossfade API is not yet exposed by this panel. Native regression source covers real pose key capture, fractional frame ticks, playback locks, pause, scrub, retiming, rig compatibility and rest cancellation. Windows build, execution and screenshot acceptance remain pending.

### Staged self-contained character binding asset

HSKN v1 embeds the validated HAMS mesh, ordered rest rig and exact stable-ID weight records in one atomically replaced file, with existing HAMS parsing and reserved temporary ownership reused. Source-level regression covers sparse logical IDs, exact weights, loaded deformation, nonempty output rejection and trailing data. No native execution, editor asset browser, manifest, Scene Document/Play integration, GPU performance or character production graduation is claimed. See [character authoring](character-authoring.md).

### Staged native character import/export

Rig & Skin can explicitly save the owned HSKN rest binding, including a clearly labeled stale rest snapshot, and instantiate a separately owned scene-connected character with its restored rig and weights. Source-level regression exercises independent imported deformation and the non-baking save path. Native execution, asset-browser/manifest/Scene Document integration, production animation libraries and graphical acceptance remain pending.

- Character viewport: implemented posed/rest bone segment evaluation, explicit X-ray bone display and nearest-segment selection with scoped input ownership. Numeric local editing remains the manipulation authority; drag gizmos and native graphical validation remain outstanding.

- Character weights: added exact-hit rest mesh ray brush bridge, movement-spaced viewport drag dabs, mutually exclusive input modes, and bounded selected-bone weight markers. Whole-stroke history, dense surface visualization, and native acceptance remain outstanding.

- Character animation library: eight lazy owned clip slots, selected-slot timeline, rig compatibility across all occupied slots, explicit crossfade control with transactional visible publication, pause/resume and target adoption. Persistent named transition graphs and native acceptance remain outstanding.

- Character IK: bounded CCD chain-tip solver, optional per-bone rest-angle constraints, residual reporting, native numeric target preview and analytic regression source. Persistent constraints, viewport target gizmos, hinge limits and native validation remain outstanding.

- Character weights: explicit stroke transactions, whole-stroke cancellation and undo/redo, bounded snapshot history, native history controls and regression source. Rig/animation history, dense visualization, stroke interpolation and native acceptance remain outstanding.

- Character viewport: shared native Move/Rotate gizmos target selected joints in explicit rig mode, with parent-frame conversion, rest/pose routing, fixed baseline cancellation and mathematical regression source. Native interactive acceptance and rig/pose history remain outstanding.

- Character weight stroke continuity: deterministic screen-space subdivision, up to 16 actual surface ray dabs per frame, endpoint retention, misses skipped and transaction rollback on invalid projection or viewport resize. No new weight authority or history system. Native source regression authored; interactive acceptance and frame-time measurements remain pending. Dense surface heatmaps remain outstanding.

- Character animation capacity: the eight-slot starting layout is expandable, with checked allocation, stable clip identities, paginated access and crossfade targeting beyond the original eight slots. Regression source covers growth and transitions. Whole-library persistence and native acceptance remain pending.

- Skeletal animation key scalability: removed the 2,048-key runtime quota; checked dynamic growth, logarithmic track selection/sampling, indexed timeline buckets and HCL2 atomic streamed persistence bypass the legacy settings entry limit. Existing v1 files retain compatibility. 32-bit time representation remains a separate limitation. Native performance and execution evidence pending.

- Character weight history: removed 16-step/8 MiB artificial quotas. Dynamically growing metadata, lossless sparse records, reserved full-snapshot fallback, allocation-free undo/redo and explicit confirmed release with visible memory accounting. Existing binding persistence is unchanged. Native execution, OS pressure handling and disk-backed history remain outstanding.

- Character IK scalability: fixed 32-pass ceiling removed. Positive caller-selected effort and tolerance, continued refinement from visible pose, and exact stop reason reporting. Native tests authored; synchronous solve cancellation, adaptive scheduling and measured native performance remain outstanding.

- Weight stroke fidelity and scalability: supersedes fixed 16-dab processing and coarsening. Dynamic FIFO retains captured segments, exact requested spacing and captured projection/brush context; elapsed-time scheduling drains pending work before committing a single transaction. Explicit rollback on lost ownership with pending work. No static sample-count quota; single-dab latency, depth-aware picking, native interaction and hardware profiling remain outstanding.

- Shared settings persistence scalability: removed fixed 4,096-entry and 16-update quotas. Ordered entries grow with checked allocation and a dynamic lookup index; atomic batches detect duplicates through a separate index and retain file/in-memory transaction semantics. Existing text format and per-record validation remain unchanged. Regression source covers 8,193 entries and 65 updates; native execution, adversarial collision profiling and streaming huge maps remain outstanding.

- Geometry editing history: zero retention policy now grows both core undo/redo stacks and matching editor component selection snapshots with checked allocation. Native creation, import, duplication and document reload use this non-evicting default; positive caller-selected retention remains supported without a 64-step engine ceiling. Snapshot metadata is reserved before publication, and moved selection snapshot ownership is cleared. Regressions cover 96 core edits and 72 native edits with undo/redo. Memory-resident full mesh snapshots still require future compression/disk backing and native validation.

### Geometry capacity continuation
- Removed the four-million-element policy ceiling from OBJ output, glTF geometry expansion, authored surface conversion, terrain upload validation and OpenGL mesh allocation. Limits now follow count representation, checked byte sizes and allocation success. GPU upload failures roll back unpublished resources. Added a 4,000,002-index CPU validation regression. Native execution, GPU failure injection, segmented draw support, source parser quotas and topology storage scalability remain outstanding.

- OBJ source capacity: removed the historical 16 MiB source, one-million-record/line and 4 KiB line ceilings. File reads use checked incremental allocation and reject embedded NUL anywhere; source records grow subject to signed index representation and actual allocation. Comments are discarded before line copying. Native regression source covers valid memory and file imports beyond all three historical quotas and malformed-tail rollback. Fixed polygon/token limits, whole-file memory residency, synchronous import scheduling, pressure-aware resource management and native execution remain outstanding.

- glTF metadata capacity: buffer, buffer-view and accessor tables allocate their measured record count with checked signed-index and byte-size constraints; a forward iterator replaces repeated indexed scans in those tables and the single-mesh primitive path. That path consumes all primitives or rejects the candidate, rather than silently truncating after 256. Tests use the last table entry beyond the old limit, 300 primitives and an invalid 301st primitive with preservation and allocation-balance assertions. Scene graph table quotas, large binary/source and URI handling, exact large integer index decoding and native execution remain outstanding.

- Large glTF sources: removed the 64 MiB source and buffer byte-length quota and the filesystem-path-sized data URI constraint for embedded buffers. OBJ and glTF share checked chunked file ingestion, with format-specific NUL handling and pointer-size allocation constraints. GLB retains its actual uint32 length fields. Index components are decoded directly as little-endian unsigned integers, without float rounding; size conversion rejects values outside the actual unsigned representation before casting. Regression sources cover exact indices across the binary32 integer boundary, an embedded buffer larger than the previous URI limit, and GLB geometry beyond a 64 MiB binary offset with malformed-length rollback. Whole-source residency, embedded URI temporary copies, exact very-large decimal JSON metadata parsing, scene graph storage quotas, native execution and resource-pressure scheduling remain outstanding.

- OBJ polygon import: replaces fixed 128-corner and 129-token arrays with checked reusable token, face-index and triangulation scratch allocations. Preflights expanded triangle counts against actual model representation, avoids signed predecessor overflow and retains geometric intersection/degeneracy checks and whole-import rollback. Regression source verifies 192-corner triangulation, winding, area, invalid boundary rejection and allocation balance. Native topology storage, large-polygon algorithm complexity and asynchronous scheduling are separate outstanding work; native execution pending.

- glTF hierarchy scalability: nodes, cameras, lights, scene selections and root references now use owned, measured arrays rather than fixed 256-item storage. Parent validation and matrix evaluation use a linear explicit chain; scene root duplication uses per-scene generation marks. Native scene instantiation uses a dynamically allocated adjacency traversal and no fixed created-entity count, preserving root preorder and selection ownership. Regression source covers 600 reverse-ordered nodes, 300 camera/light definitions and scenes, cycle rollback and allocation balance. This changes the public scene data struct layout; zero-init/load/destroy ownership remains required. Primitive/material arrays, runtime light/render capacity, resource-pressure scheduling and native execution remain outstanding.

- Partial face subdivision: incident unselected face loops now share the selected-edge midpoint instead of forming a T-junction. Neighbor identities, material regions, smoothing, interpolated corner UVs and split-edge hard/seam intent are preserved. Insufficient neighbor corner capacity rejects the transaction unchanged. Native regression and the existing authoring suite pass on Linux; Windows and graphical shading acceptance remain outstanding.

- Native face evaluation: prefer the same area-derived normal used by the public face-normal query, retaining the first-valid-cross fallback for transient cancelling surfaces. Planar tessellation repairs degenerate historical fans with the existing polygon triangulator; ordered exact collinear fan boundary chains can also split adjacent valid triangles without changing their piecewise surface, including warped loops. Regression covers planar, warped prefix/suffix/two-boundary chains, near-collinear normal stability, boundary participation, exact area and triangle export. Native Linux tests pass; broader graphical and Windows validation remains outstanding.

- Scene Objects action layout: existing measured grid now uses consistent two-column widths for short actions, with longer measured labels on full-width rows and Add Cube separated from Clone/Delete. Scroll, object identity and canonical command routing are unchanged. Native layout checks cover equal widths, narrow wrapping, full-width primary actions and transactional failure. Actual graphical, laptop and Windows acceptance remain outstanding.

- Hardware resource discovery: public read-only host CPU, physical memory, Windows commit/address-space and path-specific storage queries report validity explicitly, plus the engine exposes the limits measured by its existing graphics context probe. Unknown capacity is never replaced with invented VRAM or hardware values. An advisory working-byte calculation follows the smallest known availability after caller-selected reserve, without blocking asset sizes. Headless regression source exercises low/high memory, zero/unknown values, numeric boundary and actual host/volume queries. The separate current-process memory query reports OS working-set/peak and Windows private commit where known; Linux RSS/high-water measurements are explicitly estimated and private commit remains unknown. Linux native allocation-touch and instance-isolation checks cover CPU memory only. An editor header memory indicator uses a measured available gap without resizing the viewport; an existing Diagnostics page provides details at narrow layouts. The once-per-second sample, known/unknown formatting and header-fit logic have standalone native checks. Actual graphical/Windows acceptance, detailed resource attribution, process/container limits, actual VRAM capacity and resource-driven workload/residency integration remain outstanding.

- Texture residency queue: replaced the 64-request array and weakest-entry overwrite policy with expandable checked records. Deterministic priority/mip/FIFO processing and request coalescing retain all distinct pending textures; allocation failure preserves existing work. Both synchronous and asynchronous dispatch use one queue authority and stale revisions are cancelled rather than refreshed implicitly. Cancellation explicitly releases queue storage. Regression source covers 129 distinct requests, injected growth failure, priority order and cancellation ownership. Queue scans remain linear per selection and coalescing; measured per-frame processing, actual VRAM capacity and native execution remain outstanding.

### Measured texture residency service (2026-12-12)

Source implementation: the engine services its expandable pending queue and residency trims in measured wall-time rounds instead of a fixed per-frame count. A caller-selectable positive millisecond allowance defaults to 2 ms when the engine configuration is zero-initialized. Each round allows an upload/request and a trim opportunity before yielding, avoids spinning while asynchronous I/O is pending, and preserves unprocessed queue entries. Individual synchronous decoding, upload, and trim operations remain non-preemptible, so this is a cooperative scheduling allowance rather than a hard frame deadline. CPU-only regression source covers invalid allowances, a minimal time slice, retained requests, and repeated service to drain stale entries. Native execution, real frame-time measurements, hardware-driven VRAM budgeting, and a broader parallel scheduler remain pending.

- Expandable glTF scene primitive storage and reload: actual flattened primitive count determines CPU geometry and GPU wrapper tables; checked allocation replaces fixed 256 primitive and retired-wrapper arrays. Existing instantiated entities retain their borrowed old meshes across reload; retired wrappers remain owned until asset destruction. Regression source exercises 300 primitives, malformed input rollback, GPU upload, instantiation and reload identity. Material arrays and borrowed material identity migration are separate outstanding work; native execution and retired-resource reclamation remain pending.

- Expandable glTF materials: source material capacity follows the actual table; runtime wrappers are individually owned and remain stable across pointer-table growth, reimport and removal. Candidate preflight covers allocation and revision before publication; inactive wrappers remain retained until asset destruction. The 300-primitive parser and real renderer regression sources now exercise 300 material slots and high-index material identity across reload. The fixed scene item macro is removed. Material lookup complexity, reference-based retired-resource reclamation and native execution remain outstanding.

- Core collection scalability: removed shared arbitrary 1,048,576-record limits from shader, texture, mesh, audio, material, glTF and prefab caches, physics bodies/contacts/pairs/events and action records. Growth derives from checked size_t allocation representation. Scene creation, clone, prepared replacement and prefab instantiation use the existing 21-bit entity handle slot encoding rather than the smaller policy quota; this does not widen the handle ABI or remove separate prefab/persistence limits. Regression source exercises production growth arithmetic beyond the old quota and representability failures without giant allocations. Native execution and large collection performance remain pending; handle format widening and algorithmic indexing are separate work.

- Prefab membership scalability: removes the 4,096-member capture/load/save/refresh/instantiate quota in favor of the actual entity handle, signed persisted count and element-allocation representations. Capture parent walks use actual active membership; loader checks declared count against real distinct settings keys and validates mandatory unique source IDs before full entry allocation or dependency resolution. Sorting replaces quadratic loaded-ID duplicate detection. Regression source covers 4,097 entities through capture, persistence, instantiation, mapping, malformed declared count, duplicate IDs and allocation balance. Existing scene hierarchy transform depth and quadratic capture/instantiation algorithms remain separate outstanding work; native execution pending.

- Scene hierarchy scalability: replaces the 256-depth traversal quota and recursive transform walks with checked expandable depth scratch. Parent-chain validation uses actual scene membership. Validation reserves scratch before mutation; the commit walk reuses it without allocating. Shallow walks use inline storage, deep walks grow according to actual depth, and scene destruction releases scratch. Regression source covers 600 linked entities, leaf transform propagation, injected allocation failure preserving revision and transforms, cycle rejection, and clone independence. Child lookup still scans scene slots; adjacency indexing, overlapping multi-entity transaction semantics and native execution remain outstanding.

- Indexed scene hierarchy: intrusive stable-handle, slot-ordered root and child lists replace full scene scans in subtree transform traversal and child enumeration. Direct child count is constant-time, indexed enumeration walks the nearer end, and high-slot append and unlink are constant-time. Reparent, slot reuse, destruction promotion, clone and structural scene ownership carry the same adjacency representation without extra allocation. Regression source covers 1,025 children, reverse insertion, stable slot ordering, stale slot reuse, clone independence, root promotion, transforms and allocation balance. Arbitrary middle insertion still scans siblings; selection-owner cleanup and entity allocation still scan scene slots. Native execution pending.

- Indexed prefab capture: collects only the selected adjacency subtree with a checked growing vector, canonical slot sorting and binary source-handle lookup. Eliminates repeated whole-scene ordinal enumeration, ancestor walks and quadratic parent/selection-owner mapping during capture. Preserves original deterministic source indices, exact generation identity, unsupported-component rejection and allocation rollback. Regression source covers deep mixed-slot capture, excluded unrelated roots, injected collection growth failure and allocation balance. Refresh matching and other scene ordinal consumers remain separate work; native execution pending.

- Indexed live scene slots: maintains a sorted uint32_t slot index alongside authoritative generation-bearing entity records. Ordinal lookup is constant-time and lowest-free-slot selection is logarithmic; sequential creation appends without shifts. Reuse and destruction preserve canonical ordering; index/record allocation preflights before mutation and clone/scene replacement retain independent ownership. Regression source covers 2,049 entities, sparse deletion and reuse, stale identities, clone independence, injected growth failures and allocation balance. Middle insertion/removal shifts the live index, selection-owner cleanup still walks live members, and native execution remains pending.

- Expandable skin influences: removes the four-influence runtime quota and deterministic pruning. Immutable variable-sized blocks share unchanged rows across snapshots/history; undo/redo remains allocation-free and actual block bytes are tracked separately from history indices. HSKN v2 extends counts while preserving v1 compatibility. Editor exposes a positive count or all bones, and displays actual influence data. Regression source exercises 16 automatic and 13 painted influences, injected failure, history, persistence and analytic deformation. CPU preview performance remains separate work; native execution pending.

- Expandable skeletal ownership: replaces fixed 128-joint rigs, poses, palettes, segment arrays and IK scratch with checked ownership following actual membership and the existing uint32_t index encoding. Binding, clip, asset readers, preview, viewport and drag lifecycles migrate together. Public C struct layout changes; existing file field layouts remain unchanged and older readers still retain their former joint limit. Regression source exercises 1,026-joint hierarchy evaluation, 300-joint clip and skin assets, a 257-joint editor import and allocation failure. Native compilation, execution, graphical acceptance, measured performance and GPU skinning remain pending.

- Reclaimable brush indexing: actual retained bytes are exposed and a caller-selected byte allowance reconciles optional acceleration between three axes, one axis and exact scanning. Stroke entry trims against measured host working bytes; unknown telemetry retains the prior index and upward rebuilding is explicit. Failed upgrades preserve smaller acceleration; authoring weights/history remain authoritative. Regression source exercises transitions and allocation failure. Native execution and measured performance pending.

- Fused skeletal playback: immutable clip ownership permits exact rig comparison without repeated name-validation allocations. Single-clip samples and two-clip fades reuse matching initialized pose storage, or allocate one destination before publication. Sparse tracks retain binary lookup and no intermediate full fade poses are required. Regression source compares a 300-joint fade with independent sampling/blending, checks allocation denial and destination reuse. Native execution and measured runtime performance pending.

- Native animation integration correction: reusable sampling scratch reaches the editor start, fade, tick and external-player paths, with owner exchange only after preview publication. Removed the arbitrary 60-second editor tick ceiling; finite uint64 millisecond representation is checked before conversion. Regression source covers storage reuse, failed preview publication, long elapsed time and overflow. Native execution and performance evidence pending.

- Legacy clip capacity correction: removed the 2,048-key reader quota while retaining the legacy writer selection threshold for compatibility. Settings-backed rig and clip counts are checked against actual distinct records before allocation, and individual records still undergo full validation. Regression source covers 2,049 legacy keys and false oversized declarations. Native execution pending.

- Material table capacity correction: removed the artificial 65,537 material-slot and 65,536 region-binding ceilings. Counts follow the existing uint32 encoding and checked allocation. The opaque owner maintains table invariants locally on append/update instead of rescanning the entire mesh and material table for each record. HAMS v8 ingestion reserves only after receiving complete validated records. Regression source crosses both former quotas, round-trips the resulting tables, checks allocation-denied append and rejects false oversized declarations under a bounded allocation test. Native execution and broader mesh geometry capacity migration remain pending.

- HAMS stream allocation correction: new loads construct one candidate directly rather than allocating a full empty mesh and then another full candidate. Header record counts require actual minimum byte availability before allocation; each face's encoded corner payload is checked before its arrays are allocated. Existing-owner loads preserve descriptor and identity watermarks; new owners retain decoded watermarks and embedded stream boundaries. Regression source checks successful loading with only one mesh reserve's allocation allowance and truncated-count rejection before allocation. Native execution pending. Geometry descriptor ceilings remain a separate migration.

- Geometry descriptor capacity correction: historical 65,536 vertex/face and 131,072 edge product ceilings no longer govern the core, modeling selection, topology analysis, procedural torus/capsule or native primitive import. The existing descriptor is an explicit caller reserve; the uint32 logical ID/file representation, checked allocation sizes and lookup-table sizes determine representability. An exact initial-reserve byte estimator exposes checked storage cost. New file-authored reserves are checked against measured working-byte availability (or known physical total when availability is unknown); existing explicitly sized owners remain a caller-authorized loading route. Unknown telemetry leaves the allocator as the final resource gate. Optional import editing headroom can be omitted on resource failure. Regression source loads, analyzes and persists 65,538 active vertices with edge, face and corner reserves beyond the historical ceilings. Native execution, remaining external consumers, automatic reserve growth, process-level memory telemetry and measured large-mesh performance remain pending.
- Native vertex insertion scalability: the opaque mesh retains a derived lower bound for the first free physical vertex slot, avoiding repeated occupied-prefix scans during sequential insertion. Deletion lowers the cursor; clone and stream reconstruction rebuild it from authoritative geometry. Stable IDs, first-free slot order, file representation, existing explicit descriptor reserves and failure semantics remain unchanged. Regression source directly inserts 65,538 vertices and covers hole reuse, clone isolation, stream reconstruction, allocation-denied insertion within an existing reserve and full-reserve rejection. Native execution and measured performance remain pending; automatic reserve growth is not implemented by this slice.
- OBJ export scalability: optional checked physical-slot rank storage is populated during vertex emission, allowing face and loose-edge indices to resolve through the existing stable-ID lookup instead of rescanning occupied vertices for every reference. Known working-byte shortages or allocation denial retain the exact direct-scanning path. OBJ ordering and encoding remain unchanged. The output stream is flushed and closed even after a prior write failure before temporary-file cleanup. Regression source checks a sparse physical-slot layout and byte-equivalent export with optional allocation denied. Native execution, deliberate I/O failure proof and comparative profiling remain pending.

- Geometry capacity horizontal integration: the native viewport streams cage edges and vertex markers directly from live physical slots rather than fixed static overlay arrays. Optional incidence bits derive loose-vertex presentation in one edge pass, with exact per-vertex fallback on allocation failure. Modeling operator selection preflight follows the source descriptor. Existing UI rendering budgets and graphical acceptance require separate review; no product-wide mesh count quota is introduced.

- Large topology analysis correction: the existing cell-link scratch temporarily counts live edge incidence during the union pass, then resets to the spatial-link sentinel. This removes a full edge-reserve scan per vertex without increasing retained working storage. The expanded mesh fixture includes a loose edge connecting the first and highest vertex IDs and checks exact isolation, valence, component count and persistence. Native execution and profiling pending.


### Staged triangle refinement, capture and pixel tile persistence

Length-threshold triangle refinement, captured viewport sculpt strokes and 64 by 64 UV tile painting are implemented in the existing native editor. Modeling project v2/v3 persists the committed tile and stored recipe; HAMS stays geometry-only. Version 3 publishes an immutable geometry generation and commits the project manifest as one authority. An explicit-budget endpoint coarsening API and strict Simplify modifier provide a conservative candidate path; general coarsening across protected features, automatic LOD asset assignment, global intersection validation, general retopology, arbitrary-resolution painting, broader material projection, and complete cross-owner scene persistence remain open; live viewport sculpt preview is implemented. Separately validated modeling-branch Windows suites passed; individual graphical acceptance and integrated-candidate validation remain required. See [native authoring](authoring-mesh.md).

### Native modeling candidate verification

| Contract | Scoped evidence | Remaining acceptance |
| --- | --- | --- |
| Sculpt capture and selection | Dynamic sample storage and shared live topology admission. A 129 dab evaluation matches separate ordered edits. Growth failure preserves prior samples. | Windows viewport and selection preview, cancellation and scene history. The interactive visit allowance remains a frame scheduling hint, not an offline stroke cap. |
| UV paint | Brush and four connected Fill share object history. Sparse and packed differences support allocation free Undo and Redo. Invalid ink is rejected before export. | Hosted interaction, TGA parity, successful and failed project reopen. Session history is intentionally cleared on successful reload. |
| Geometry and interchange | Shared midpoint with separate corner UVs, HAMS to PLY edge attributes, allocation rollback and skin weight persistence have focused native tests. | Combined editor, rig, material restoration, render and lifecycle checks on this exact candidate. |

This scope does not close the wider modeling or engine matrix. Keep the outstanding items above open until their own acceptance evidence exists.

### Live sculpt and topology follow-up

Viewport sculpting evaluates accepted hits against the displayed candidate while keeping committed geometry unchanged until Apply. Scene tests cover second-hit depth, failed refresh, cancellation and source history. The Windows check now observes the preview before pointer release.

Retriangulate and Recover Quads use the existing modifier, recipe and face loop systems. Focused tests cover protected edges, mapping continuity, live handles, loose geometry, scene history and allocation rollback. General curved surface reconstruction and exact hosted graphical acceptance remain open.


### Layered paint

The indexed tile now supports ordered overlays, visibility, per-layer editing, reversible structural changes and version 4 storage. Older flat projects still read. Native checks cover failed allocation, malformed layer data, retained hidden pixels and scene reopen. Graphical interaction and exported composite parity require hosted validation. Continuous alpha, arbitrary resolution and projection remain separate.

Native UV Apply Color snapshots the visible composite into a manager owned base color texture on an owned material. The material recipe persists separately from working layers. Cloud tests cover RGBA row orientation, independent settings keys, immutable recipe capture and nine failed allocation boundaries. Actual GPU sampling, material history and full editor reopen remain acceptance gates.

### Native geometry scene transaction (staged)

The existing project-save transaction accepts an explicit set of committed HAMS
meshes bound to existing Scene Document IDs. It stages each native source under a
confined immutable, no-clobber generation, then publishes the scene and project
manifest through the same transaction. Unlisted source identities and all other
document fields remain unchanged. Rejected duplicate IDs and existing asset
ownership leave the original document untouched. A failed save removes only the
run-owned, identity-verified unpublished files; an uncertain scene rollback
retains new generations rather than risk a dangling reference. Successful
replacement preserves prior generations. The registered headless regression
saves, reopens and verifies two distinct native meshes, replaces one while
keeping the other, and checks a blocked manifest stage and rejected overwrite.
The staged editor integration routes normal Save, Save As and transition Save
through the same prepared geometry transaction. Geometry revision and document
source identity track dirty state without rewriting unchanged generations. A
new project-relative directory is admitted only after ancestor inspection.
Open Scene and deferred native startup prepare editable HAMS owners and their
ordinary editor physics bindings before publishing the candidate. Native Reload without terrain uses
the isolated Open path. Terrain-inclusive Reload supports the existing
same-ID editable owner set with contact-free static box bodies; it prepares
new owners in the existing cloned-scene transaction, validates all body
checkpoints, and swaps ownership without replacing the terrain world or
committing terrain history early. Remapped/new owners, active gestures,
contacts, joints or unsupported body changes fail closed. HSCN v28
references immutable metadata generations containing stored modifier recipes
and working indexed paint layers, visibility and active layer through the
existing codecs. Applied paint has a separate immutable indexed-tile recipe
for file-backed basic-lit native material definitions; Scene Open reconstructs
that texture and definition before renderer binding. Version-3 metadata embeds
the existing material schema for basic-lit runtime definitions with durable
texture dependencies, keeping base and instance overrides distinct. Unsupported
shader and texture authorities and live previews fail closed. Later metadata
versions below add rigs, committed weights and authored clip slots. Runtime
playback restoration and rendered acceptance remain open. The
coordinator and editable-source regressions cover rollback and ownership. Real
Windows graphical and Play acceptance, broader terrain-inclusive structural
reload and full native content authoring remain open.

### Native project recovery on the reconciled scene branch

Base e50dad47feea3adc83f8761593cdb3c53e8a500b passed hosted run 52086073628. That result covers the base only. Project reload previously rejected mirrored transforms and defaulted malformed visibility to hidden. Focused reproductions failed before repair. Signed scale now follows scene admission. Required visibility and v2/v3 material flags use checked boolean parsing. The existing canonical scene metadata comparison already rejected contradictory applied and layered flags. Five additional rejection cases guard that behavior.

Cloud GCC ASan/UBSan passed the settings suite and the object harness (renderer seam, projection, quad recovery, project reopen, zero final tracked allocations). Native scene transaction checks passed with 41 geometry, 292 material definition and 192 rich metadata allocation boundaries. Hosted exact build, real rendered mirrored objects, material flags in editor, owner scene and broad modeling closure remain open.

### Projected paint strokes

One selected object, active layer and tile are supported. Same face samples interpolate, missed rays break continuity, and release produces one history record. The ASan/UBSan object harness checked a 17 texel segment, undo, redo, stale edit rejection, a miss and failed history allocation. Graphical drag, multi-object occlusion, continuity over adjacent faces and physically rendered base color acceptance remain open.

### Editable scene rest rigs

Scene metadata version 4 embeds the existing skeleton settings codec and the prior material payload. Older versions are retained for objects without a rig. Focused sanitizer checks restored a two joint hierarchy with modifier and hidden overlay, rejected corrupt bone counts, and preserved the previous owner. The material plus rig decode passed 308 injected allocation failures. Live pose remains transient. Later versions extend this format with binding and animation data. The viewport input harness on 372cb1e8 checked release, camera changes, bounds changes, lost frames and capture loss with the native camera and viewport code, simulated frame counter and renderer seam.

### Bound scene metadata

Version 5 uses the HAMS rest mesh and existing skeleton codec, with the HSKN row reader and writer shared by file and scene storage. Indexed chunks carry exact binary32 values across settings boundaries. Active weight edits and stale bindings cannot publish. Editor reopen transfers a validated independent binding without auto weighting. Focused GCC sanitizer tests passed the skin suite including 64 influences and 20 decode allocation failures, manual 0.125/0.875 weight restoration, corrupt row rejection and a file backed HSCN transaction. Real Play and visible deformed scene acceptance remain open.

### Animation scene metadata

Version 6 preserves selected and empty slots, duration, sparse keys and interpolation alongside a validated rest rig and optional bound weights. The editor harness reopened nine slots, checked a midpoint pose and rejected a missing key without replacing the live owner. Skeletal animation and player suites passed under GCC ASan/UBSan. The native HSCN transaction reopened a bound clip from published files. Of 225 injected decoder allocation failures, 224 rejected publication and one optional index fallback reencoded to exactly equal settings. No claims of real GPU, terrain plus animation, Play or cross platform closure follow from these tests.

### Curved surface refinement and array admission

The opt in Curved Retopo modifier passed 36 two threshold and protection cases across dense and sparse descriptors. The editor harness exercised preview, apply, undo and redo. Global cage construction and cross patch intersection checks remain open. A 33 copy recipe previously failed despite sufficient reserved geometry. It now evaluates to 264 vertices and 198 faces. The same descriptor rejects 34 copies without modifying the source. The span evaluator accepts 17 active descriptors and rejects unrepresentable byte counts. The fixed inline recipe and editor storage are still separate limits. Strict optimized GCC tests passed modifiers, topology, quad recovery, sculpt, automatic UV, binding, animation and playback. ASan/UBSan passed the affected modifier and object tests.

### Play slot transitions

The Play coordinator transfers ownership of the decoded slot array with the skin binding. The skeletal player borrows those clips. Fixed ticks stage the player and skin geometry together. The active slot changes only on commit. No scene format change is required.

The native geometry test includes the saved two actor fixture. Run its executable with `--check-native-animation <existing-empty-directory>` from the staged asset root for focused coverage of reopen, clamp to loop blending, paused stepping, rendered midpoint and rest, failed tick rollback, Stop and authored startup. The fixture measures deformation only. Graphical input acceptance, persistent cursor restoration, physical gait and production character acceptance are separate gates.

### Standalone rigged project recovery

A project save, clip discard and reload originally left the clip absent and binding stale. Project v5 now uses the same editable payload and ownership transfer as scene reopen. The GCC sanitizer object harness verified the restored half time pose and current binding. Removing a required key rejected the reload and retained the exact live clip, binding, render revision and tracked allocation count. The owned clip timeline regression passed. Full graphical project recovery remains open.

### Native project integration checkpoint

Windows runs 52114857208, 52116039798 and 52116758987 passed all three jobs for PRs #225, #226 and #227 respectively. The combined candidate builds on 53628ff5 and aba0492e. Focused cloud ASan/UBSan object authoring passed with zero tracked live allocations. Windows verification remains open for the new editor sequence that binds a root, records a key, saves, deletes the key and reloads while checking independent paint and applied texture state. This sequence does not certify animated playback or multi-bone deformation.

### Fast projected strokes

A 150 pixel viewport move ending off the triangle missed a covered texel in the prior input handler. The same camera and input regression passes after segment sampling, including capture loss, discontinuous frame, camera change, viewport change and undo. GCC ASan/UBSan focused object tests with renderer seam passed, including a second island beyond a gap, no intervening UV chord, invalid input and zero tracked live allocations. Strict GCC C17 syntax checks passed with the test seam enabled. Work scales with sampled pixels times face slots. Dense mesh performance, occlusion by other objects and exact Windows acceptance remain open.

### Layer editing and recovery

Duplicate and Merge Down reuse the existing object paint stack and settings format. Merge retains displaced colors in the detached layer and stores one coverage bit per texel. Focused GCC ASan/UBSan modeling selection checks passed with zero tracked live allocations, including repeated merge replay, copy independence, visibility rejection, allocation failure, redo preservation and settings round trip. Windows control interaction and arbitrary resolution with continuous alpha remain open.

### Round texture brush

The atlas and surface projection share a clipped disk rasterizer. GCC C17 strict syntax passed. Focused ASan/UBSan checks passed for every integer radius through full corner coverage, horizontal stroke and erasure, projected radius changes, undo, viewport drag and capture cancellation, with zero tracked live allocations. Editor control acceptance, seam masks, opacity and arbitrary resolution remain open.

### Indexed layer orientation

Strict GCC C17 syntax and focused ASan/UBSan modeling selection passed with zero tracked live allocations. Tests cover exact clockwise coordinates, inverse rotation after settings reload, both reflections, hidden layers, independent base pixels and retained redo after allocation failure. The Windows sequence now compares the applied texture and source mesh during rotation. Its result remains pending.

### Retopology fan correction

The adjacent trapezoid regression reproduced a missing right diagonal replacement. Planar and curved passes now accept separate spokes sharing one endpoint. A closed fan test confirms that only one identical pole pair is created, and protecting the first candidate admits the second. GCC strict optimized modifier, topology, quad recovery (25 rollback boundaries), sculpt and automatic UV tests passed. The ASan/UBSan modifier suite passed. Full guided retopology, performance on dense scenes and Windows acceptance remain open.

### Selected retopology regions

The shared planar and curved evaluator accepts an explicit set of source face IDs for a single pass. GCC optimized geometry suites (modifier, topology, quad recovery, sculpt and automatic UV) and focused ASan/UBSan modifier and object tests passed. Coverage includes duplicate and missing IDs, boundary isolation, no gain, allocation failure, cancel, apply, undo, redo, retained selection and HAMS reopen. The object harness used a renderer seam and ended with zero tracked live allocations. Windows interaction with these controls, freeform guides and reference surface snapping remain open.

### Fast viewport sculpt capture

A 125 pixel move over the test triangle produced only two dabs. Sampling the visible surface between events produced 13 dabs in the same held drag. The cloud camera and viewport harness passed stationary hold, release, commit and undo. The focused GCC ASan/UBSan object harness passed spacing, missed ray, failed allocation, retained preview and cancel checks. The shared paint path also passed its viewport regression. Both use a renderer seam. Dense mesh latency and hardware presentation are unverified.

### Sculpt frame admission

With admission set to one dab in the viewport harness, a second frame previously discarded the gesture even when each frame contained one dab. The same case now passes with two accumulated dabs. A 256 frame regression reuses one sample slot, checks spacing across frames and still rejects excess work within each frame. GCC strict syntax, focused ASan/UBSan selection and object runs and both viewport harnesses passed. One held 125 pixel move again produced 13 dabs. The per-frame topology budget and full cancellation on overflow remain in effect. No dense scene frame time or physical graphics claim.

### Hosted region acceptance and workload measurement

The #235 head efb24ec06cee40b6727e54b29222c740e3c96aa5 contained all 48 branch heads checked by comparison. Run 52156878414 passed the sanitizer job. Release job 161280495324 reached CTest at 19:18:22 UTC and the combined configure, build and test step timed out at 19:29:24. No final test result was available. The preceding #234 Release took 1,061 seconds including 621 seconds of testing. Hosted Release now requests processor parallelism for build targets only. CTest remains sequential with its original limits and reports the last started test during long runs.

New checks pending execution include visible Shear, Triangulate, Face selection, regional preview, cancellation, apply and history. The modifier suite records clock timings for regional evaluation and eight sculpt dabs on 12, 3072 and 12288 triangles. These observations do not establish an interactive frame budget or GPU performance.

### Kiln Court scene and editable vessel

Candidate based on 8055c57f346c0ac829d51f70205643d4634a191b. Added a tapered vessel through the native revolution builder and Scene Objects command. The asset controller regression includes its recipe, geometry counts and part kind on reopen. The original Kiln Court fixture assembles 15 native meshes with two merchandise displays, nested shade, courtyard, tree, checkout, inspection prompts, static collision and material overrides. Its transaction test requires distinct geometry ownership, exact scene and mesh reload, rejection of conflicting sources, preservation of the prior scene, and a display move without rewriting assets.

The native hierarchy check reproduced the original local-offset/world-transform mismatch after save and reopen. The fixture now publishes world transforms and moves the actual runtime display subtree; all 15 authored world positions and local offsets, unchanged neighbors, prior generation after a rejected publication, and a fresh reopen after successful movement are checked. The fixture is generated inside the test directory and is not a shipped game scene. Rendering, walking the route, interactive purchasing, editor undo/redo and Play acceptance remain open.

### Sculpt batch reuse

Private candidate positions and previously verified face normals are reused between dabs; normal and neighborhood sums are computed only for modes requiring them. All finite, edge, face collapse and orientation checks remain. The mixed-brush test compares a batched operation with independently committed dabs, and the 12-, 3072- and 12288-face native stress meshes serialize byte-identically against the prior kernel. Seven alternating cloud CPU workload pairs observed median 35.114 ms versus 22.432 ms for the 12288-face, eight-Grab-dab case; this is a sampled CPU workload, not a guaranteed frame rate or hardware acceptance. Exact hosted and physical graphical acceptance remain separate.

### Native market startup and authored camera integrity

The real Sandbox startup initially fell back to the default scene: candidate gizmo helpers were being looked up as persisted records. The coordinator now enumerates its canonical authored document and resolves the existing generation-checked binding for each record; helper entities cannot become authored owners. Native startup diagnostics preserve errors and MCP output stays JSON-only. First-frame fallback framing no longer replaces an explicitly authored camera restored by the scene bridge. The native 49-object market fixture can be generated into a new owned directory for actual executable acceptance. Planar and render-only objects no longer acquire invalid editor proxy boxes; authored static root boxes retain their exact validated bounds. The Linux Mesa software OpenGL editor opened all 49 independently editable objects with the saved cameras, captured three distinct views, extruded a planter, verified undo/redo, saved and reopened the edit in a new process. Actual Play input exercised movement, aiming, checkout interaction and Stop without changing the saved scene. Ordinary saved asset scenes use the same transactional startup path, so a reused entity ID cannot inherit a stale default authoring owner. This remains a blockout/engineering test, not final art, physical GPU, separate game-project, or complete gameplay acceptance.

### Component selection, manipulation and visibility integrity

Native editor-created tree and grass panels and vessel closures preserve authored
quad topology. Cones preserve true apex triangles while exposing longitudinal
quad bands. All thirteen native primitive kinds were exercised; renderer
triangulation does not split a logical authored quad into separate pick IDs.
Existing baked sources are not silently retopologized. Opt-in OBJ provenance
preserves validated original convex planar polygon grouping and exact draw
triangle winding and corner attributes, without changing render-only OBJ loads.
Concave/nonplanar source faces retain their original validated triangles with an
explicit fallback count. The native file import API is available and Make Editable supports bound ordinary OBJ asset documents with separate native HAMS publication; actual editor Make Editable, native quad extrusion, real Save input and fresh reopening were verified without changing the original OBJ. General asset insertion and independent physical Windows acceptance remain separate. Exact coincident positions weld
without collapsing distinct nearby features.

Move, Rotate and Scale use selected source geometry, not the owning entity's
transform. Pointer and keyboard previews commit one history entry or cancel
without mutation; numeric identity and stationary clicks do not create edits.
Selection IDs are revalidated after topology changes, and active pivots survive
mode changes when still valid. The visible and hit-tested gizmo geometry share
clipping and ownership. The cone apex ID is initialized before any dependent
construction, retaining the successful-creation guard.

Normal click, hover and box selection share visibility rules. Unrelated opaque
rendered triangles use actual indexed geometry, drawn LOD, materials, hierarchy,
and culling without retaining a second permanent CPU geometry buffer. Source
vertex/edge selection also rejects unrelated faces on the same mesh; incident
faces preserve useful proximity behavior. X-Ray bypasses occlusion but preserves
the editor's front-facing selection policy. A box ray already identifies its
projected vertex or edge sample and does not repeat ambiguous pointer ranking.
The shared public triangle intersection uses scale-aware double-precision
arithmetic and an optional winding-culling policy. Point and edge pointer
ranking separates proximity from depth; an exact aligned component no longer
loses to a nearby off-axis component merely because it is closer. Parallel
segments and endpoint-constrained rays return the correct forward depth. Headless visibility reports
renderer unavailability rather than claiming visible geometry.

Independent cloud software OpenGL gates verified actual pointer Scale, keyboard
G/R/S, scene-owner invariance, cancel and history; native visible tree, grass and
cone captures; normal rear-face hover/click exclusion and X-Ray selection;
mesh openings, hierarchy, LOD, mirrored geometry and allocation/renderer
failures. Dense fixtures verified 1,024 face, 1,089 vertex and 2,112 edge
selection counts. A transient prepared spatial index accelerated dense perspective vertex and edge box selection from about 493 and 1,035 ms to 11 and 15 ms on the same cloud fixture, preserving the counts with about 131 KB of temporary tracked storage. Face selection reuses the prepared broad phase while preserving exact logical face and fan order, reducing the same 1,024-face fixture from about 429 to 85 ms with a source blocker and 487 to 94 ms with an external opaque blocker. An independent 8,424-case logical-ID/depth/status comparison preserved original slot-order ties. Cloud measurements do not establish laptop performance. The scoped Release
client and renderer-free configurations passed 142 and 106 CTest entries,
respectively, on the reconciled candidate before the separate hosted acceptance
migration. The actual Windows package interaction and full physical play/scene
acceptance remain independent gates; none are inferred from cloud results.

### Earlier independent candidate evidence

A focused sanitizer harness with injected input observed one entity write
during component Scale. With the shared component transaction, Scale cancel
and Rotate confirm followed by undo and redo produced zero entity writes and
zero outstanding tracked allocations. The Windows visible workflow now checks
both keys against source, preview, history and world transform observations.
That graphical gate and the MSVC repair still require a new hosted result.

### Bay Supply project and interaction checks

Run 52191392678 on 1468903b3232fe0c982cb2fa16bd3fc09e43a390 passed the
Windows sanitizer job after the cone repair. That result predates Bay Supply.
The new public project uses 49 editable sources. Three camera exports passed
GCC ASan and UBSan scene round trips along with the original 15 object market.
Tests verify unique saved sources, world and local shelf offsets, moving stock
with a parent, duplicate ownership rejection and unchanged geometry files.
The native scene transaction suite exercised 41 allocation boundaries, plus
292 runtime definition, 308 rig, 192 rich metadata and 225 animation boundaries.

The direct project loader omitted local bounds. A focused loader harness
using stub graphics failed on the first reopened object. Publishing mesh and
bounds together restored all 49 and resolved the primer and sales counter
from the aisle. Windows tests exercise opening the project, interaction range,
isolated Play, selection and face history. Exterior, aisle, checkout and edit
captures require independent review. The fixture has no purchase logic,
cashier behavior, player route or standalone package acceptance yet.

Debug and Release in 52191392678 both stopped at MSVC C4701 for the
component pivot. Both pivot locals now start initialized, and failure paths
still reject invalid selections. A separate regression showed the Normal
handle pointing against reflected face winding. The selection and gizmo paths
now share the cofactor transform. Positive, single and double reflection
cases passed the focused sanitizer test. Windows revalidation remains open.

### Surface selection and polygon evaluation follow-up

Parent tree b3764c136cac811b3a8afe38176b08c7548e60e1 passed hosted sanitizer
in run 52192421806. That evidence excludes the changes below.

* Reproduced projected brush hits through a foreground mesh and a false
  surface across a cutout. Brush depth now uses the eligible scene mesh
  test. Evaluation, overlays, box sampling and ray UVs share corner indices.
  The notched panel has area 10, six positive triangles and no hit inside
  the opening. Allocation failure leaves UV output and selection unchanged.
* Reproduced failure to move a face with three leading collinear corners
  and failure to frame a 48 sided cap. Normal movement uses polygon winding.
  Hover, selected outline and bounds borrow the validated source loop.
  Both caps retain all corners. The small output buffer case still fails.
* Strict GCC syntax and six focused ASan/UBSan cases passed with zero live
  Henka allocations. Separate bounds and keyboard harnesses passed using
  editor code with graphics stubs. Eleven optimized native suites passed.
  One 12,288 triangle sample took 34.606 ms for retopology and 23.288 ms
  for sculpt. This measures CPU operations, not interactive frame times.

Open checks include Windows integration, physical pointer and DPI behavior,
view dependent visibility for animated and alpha masked blockers, warped
polygon policy, and visual review of the saved store and standalone player.

### Elapsed Play time

An isolated editor dispatch with a counting tick callback produced 30, 60
and 144 ticks over one second at those display rates. The fixed step now
accumulates elapsed time and shares its rate with native rigs. A wider
sweep caught floating point drift at 49 Hz. After compensation, all 997
integer rates from 4 through 1000 Hz produced 60 ticks in the same harness.
The physics admission window bounds each update and retains remaining
time. Strict GCC syntax passed. Actual rendered rig checks for 30, 60 and
144 Hz, pause, invalid time and retained stall time await Windows execution.

### Direct project player

The sandbox executable now accepts a saved project directory with
`--play-project`. It uses the project loader, Play clone, camera controls,
interaction dispatch, audio runtime and fixed simulation without editor UI.
The package test creates an aisle project, checks one rendered frame for
draws and dropped entities, and compares file hashes before and after.
GCC strict syntax passed. Four sanitizer callback cases used simulated
renderer counters and tick results with a real scene camera. Success,
zero draws, dropped entities and failed tick behaved as expected.
Independent native software-OpenGL execution opened the copied 49-object
project in the hidden render check, and actual F/W/F/Escape input remained
nonfatal while moving the camera; all 51 project files stayed unchanged.
Physical output queue saturation formerly terminated Play, despite successful
simulation. Bounded queue/device errors now warn and retry; an invalid
simulation delta remains fatal. A persistent native project-player test
exercises the real bounded SDL queue, recovery and fatal negative control;
an empty saved scene also fails the measured draw gate. Windows package execution, physical audio
hardware, collision-controlled navigation and distributable export remain open.

### Individual face transforms and small blockers

Individual Normal rotation failed on the collinear source and numeric
rotation could transform shared corners repeatedly. Both routes now use
the gizmo's disjoint face rule. Normal rotation computes winding once
per face. The regression checks quarter turn coordinates, undo and
rejection without a revision change on 50 connected faces.

An opaque 0.5 mm panel missed a center ray. The shared triangle predicate
now uses double precision and a determinant tolerance relative to its
products. Center, short ray and outside controls passed. Strict GCC syntax
and the six focused sanitizer cases passed with zero live Henka allocations.
The scene query harness still hit Primer and Sales counter on reopened
geometry. Actual editor depth and precision review remain open.

### Store restore and camera clipping

Windows run 52192421806 at 664fcdbc895dc45caf4f1a3f46ef2d3fb9e93c85
passed sanitizer. Debug and Release each passed 209 of 212. The store
round trips and native Play targeting passed. All three editor opens
missed the required 49 records before capture. A separate sanitizer
harness reproduced failure in the editor physics binding at Tool sign
with zero Z extent. The independent repair proposed positive floating-point resolution for degenerate editor proxy axes. The reconciled scene restoration instead keeps render-only surfaces unbound and attaches only explicitly authorized, matching editor proxies; the generic helper remains confined to existing editor proxy operations. The 49-object editor-open and Play proofs above apply to the reconciled approach.

Off-axis orthographic selection incorrectly used a perspective facing
test. The repaired parallel view passed both selection modes before a
second regression exposed selection beyond the far plane. The new screen
segment and depth checks need hosted verification. The earlier independent candidate was applied to parent a30b9ecee8d0b57f8362c166068fee57361960d6. The reconciled version retains the shared near/far segment and authoritative renderer occlusion; current combined validation remains separate.


### Native scene authoring registry capacity

A valid 73-object scene formerly failed startup at the unrelated 64-part asset
limit, leaving only the default ground. Native editor owners and optional
physics bindings now reserve matched dynamic storage with checked sizes and
transactional publication. The scene format's own validation remains intact;
no arbitrary editor limit is substituted. A native graphical run opened all
73 editable records, added a native Cube through the visible tool (74 total),
edited the last original owner, verified undo/redo and unchanged neighbor
geometry, saved and reopened all 74 records. A separate native Delete click
returned to 73 without changing the original owners. Native automated coverage
checks that partial allocation failures preserve the previous slots and that
the registry grows past 64. The physics world's independent admission rules
remain in force. Physical Windows acceptance of this expanded fixture is open.


### Reconciled planar tessellation and selection

The shared source-corner tessellation now drives evaluated triangles, overlays,
paint rays, normal pointer and prepared box selection consistently. Concave
planar notches therefore neither render nor occlude through their cutouts.
Non-simple or dynamically deformed loops outside the strict planar
triangulation domain retain the existing preview-compatible fan, not a
pretended general remeshing result; allocation and capacity failures propagate.
The renderer's actual opaque draw policy remains authoritative for other
objects. A focused negative control restored the old prepared fan and falsely
occluded the notch, while the reconciled code passed. Strict C17 object
authoring and ten independent ray/mesh/UV/sculpt/modifier/vegetation suites passed.


### MCP transport and viewport parity

MCP mode reserves an exclusive, non-inherited copy of its original protocol
output before initialization. Runtime CRT, engine, SDL, typography and
capture diagnostics use the process-local diagnostic stream, leaving JSON-RPC
responses on their own checked and flushed stream through shutdown. An actual
captured 49-object scene reproduced non-JSON diagnostic pollution in the
previous process; isolation removed it without suppressing the diagnostics
or changing existing authored files. Normal non-MCP output is unchanged.

Normal and X-Ray hover/click now use the same transformed source-winding
eligibility as box selection in perspective and orthographic views. X-Ray
still bypasses occluders, but cannot choose rear-facing components. Loose-edge
endpoints have no adjacent winding to reject, and are selectable. A mirrored,
nonuniform source exposed the former disagreement; a focused overlapping
layer test preserved Normal selection when the eligible surface was hidden
and chose the eligible farther component in X-Ray. Screen-pixel-proportional
proximity is now addressed in the following scoped validation; broader
production-scale clipped-polygon selection remains an independent concern.


### Learned validation safeguards

The earlier Windows Debug native-geometry test timed out after an assertion
compared a current rig mesh against a stale pre-rate-sweep pointer. The
failure-injection witness now captures both current runtime mesh identities
and phases immediately before injection, preserving the same rollback
assertions. Windows test assertions report to stderr rather than an unattended
modal dialog. Fixed-name exclusive test-file reservations now use unique
owned paths, so a failed character fixture cannot poison a later invocation.
An isolated test preserved all preexisting sentinel files through concurrent
and repeated executions. The aggregate and overlapping object-authoring
suite share a narrow fixture resource lock.


### Logical-pixel selection and modifier accessibility

Real pointer input on the same orthographic editor fixture formerly selected
vertices and edges 20 logical pixels away when zoomed near, but missed even
4 pixels when zoomed far. Both paths of real pointer selection now share
screen-space proximity, the outline's logical sizing, viewport and camera
clipping, and visibility at the sampled source point. A native actual
pointer run at projection heights 2 and 100 accepted 4 pixels and rejected
20 pixels for both component modes. Focused native regressions check
perspective-correct depth and simulated 100%, 150% and 200% DPI conversion.
Physical high-DPI validation and representative dense-mesh pointer latency
remain distinct gates where not independently measured.

Right Ctrl and Right Alt formerly mapped to unknown in the actual SDL input
path. Right Ctrl now works for built-in Ctrl actions; Right Alt is distinct
and does not alias Left Alt or Ctrl, avoiding automatic AltGr shortcuts.
The custom profile loader validates the completed candidate rather than
misinterpreting a binding's temporary serialization order. Native regressions
cover both-key release, focus loss, right-key workflows, text events and
persisted profile conflicts. No keyboard-only or screen-reader conformance
claim is implied.


The screen-space pointer query is more expensive than the former incorrect
raw-world radius in one dense cloud sample (1,089 vertices and 2,112 edges):
vertex about 1.586 ms vs 0.091 ms, edge about 6.457 ms vs 0.333 ms.
Prepared camera projection now shares the same authoritative view-projection
calculation once per query, without a persistent mesh cache. The same workload
measured about 0.082 ms per vertex query and 0.559 ms per edge query. An
independent 1,458-case camera projection oracle matched the prior point
results, including rotated perspective and orthographic cameras. These are
cloud measurements, not physical laptop performance. Explicit initial values
preserve the existing success guards and address a Windows C4701 compiler warning.

The previous transform dispatch also intercepted Ctrl+M before the visible
workspace could handle it. Actual native focus, maximization and restoration
passed at 100% and 200% UI scale after the shortcut priority repair. Plain M,
an already active modal transform, Escape restoration and captured-camera
input remained intact in independent negative controls. The packaged
typography lane checks the exact header expansion and restoration without
an additional renderer launch.


### Screen brush bounds and keyboard-safe dirty-scene decisions

Screen-space sculpt, projection-paint and queued skin-weight routing now
use the same camera near-to-far segment as selection rather than an
effectively unbounded ray.
A real orthographic viewport stroke previously produced an identical preview
on in-frustum and far-clipped source geometry. The clipped stroke now leaves
both source and displayed geometry unchanged, while the in-frustum stroke produces
an editable preview and retains the source until Apply. Native actual
Cancel, repeated stroke, Apply, Undo and Redo retained exact expected
positions and topology; a saved native authoring generation was reloaded
and published through real scene Save, then reopened in a fresh application
with the edited positions and material topology intact. Native controls
cover both perspective and orthographic clipping and preserve existing
brush history and raw programmatic-ray contracts. A real two-bone native
fixture also reproduced a clipped queued sample altering weights; near and
far clipped samples now preserve weights, while a visible sample produces
a normalized blend and undo restores the previous binding.

The dirty-scene Save/Discard/Cancel dialog formerly required a pointer for
all three actions apart from Escape. Its opt-in navigation buttons now use
the existing UI action/focus path. Enter without a focused option remains
inert. Actual native scene editing and keyboard Cancel retained the dirty
mesh and source files; keyboard Discard reloaded the original topology;
keyboard Save published a new generation; real in-process reload and an
independent fresh process both restored the edit while preserving original
HAMS bytes. Actual 100% and 200% UI scale flows passed and the visible focus
border was measured in native capture. The existing packaged authoring
test checks keyboard Cancel and Discard. Broader keyboard-only and physical
assistive technology acceptance remain open.


A representative real two-face Retriangulate workflow passed additive viewport
selection, preview, Cancel, repeated preview, Apply, Undo, Redo, scene Save
and fresh reopening. A separate native read of original and saved HAMS
confirmed all six vertex identities/positions, all four face identities and
material/smoothing records, and the two neighboring faces' ordered vertices,
edges and corner UVs remained intact; only the selected diagonal changed.
This is selected-region acceptance on the tested fixture, not generalized
automatic retopology completion.


### Scene Objects keyboard selection and focus

The active Scene Objects panel now enrolls its real rows and page controls
in the shared UI navigation inventory. The prior 256-item navigation limit
is replaced by checked demand growth under the existing UI draw-resource
ceiling. The actual 49-object native scene exercised Tab, Down, Enter,
Next and Previous pages, nested-object selection, focus departure and
pointer selection. Page changes preserve the selected object, an unfocused
Enter cannot activate a stale row, and modal actions do not activate the
old hierarchy focus. Original authored project and mesh bytes remained
unchanged. A separate native 200% scale run selected the first reachable
row and measured its focus border; the full 100% flow exercised nested
selection and paging. The packaged authoring gate now requires canonical
keyboard selection for the Ground row. Tree expansion/collapse, broader
keyboard-only authoring and platform assistive-technology acceptance are
still open.


### Implicit native rendering and projection control visibility

An enabled native authoring mesh or primitive with no explicit material path
or override could open without a shader, leaving valid geometry absent from
the rendered scene. The native authoring coordinator now materializes the
same basic shader used by the default native material. Unmodified implicit
material state stays implicit and clean when saved; a real color change
becomes an explicit override without changing neighboring objects. Native
regressions cover both source kinds, actual opaque occlusion, isolated Play,
clean-state checks and document save. Actual rendered viewport captures
confirmed the default opaque blocker rejects a projected paint stroke, a
visible sculpt stroke changes the displayed geometry, and the selected-region
Retriangulate preview survives real Apply/Undo/Redo/Save and fresh reopen.
The earlier clipping-only fixture did not establish rendered visibility until
this shader correction was independently exercised.

The view compass originally emitted its projection label and button before
the nearly opaque shared information backing, obscuring the interactive
Persp/Ortho control. The backing is now emitted first, preserving the existing
interaction and camera paths. The native ordered-quad regression covers idle,
hover and hidden information states. A matched 200% actual viewport capture
showed the previously dim label region become legible: 166 bright pixels
versus zero before the repair, without asserting generalized contrast
conformance.


### Responsive hierarchy paging and native paint ownership

Actual 1280x720 at 200% UI scale exposed overlapping Previous/Next hit targets
and a page counter outside the Scene Objects panel. The shared measured pager
now reserves space for a single-row counter where it fits and stacks the
counter above nonoverlapping full-size buttons in a narrow panel. Tests
cover logical widths 90 through 500 and counts through INT_MAX. Actual
keyboard and pointer Next/Previous at 100% and 200% preserve the selected
object and authored bytes; the existing packaged telemetry parser now rejects
overlapping hit rectangles.

Fresh reopen of a scene with applied and independently edited working paint
layers restored the effective manager-owned texture but lost the editor's
native material owner binding. Reselecting now reuses only the existing
valid manager-owned identity, without promotion or allocation of a second
material. An unrelated default-material neighbor remains unowned. Actual
projected/layered paint and UV apply/cancel/history, Save, fresh reopen,
selection switching, and Apply of the working layer directly after reopen
retained source and working state, changed only the intended applied texture,
and preserved the original HAMS and native metadata generation. A second
fresh process recovered the new applied texture and existing material identity.

The custom asset-root primitive fixture now separately verifies a missing
required shader rejects scene construction without publishing a live scene or
changing the persisted manifest/scene. The same supplied distribution shader
is staged into the fixture's explicitly configured root and real primitive
reopen then verifies the shader, original identities, dimensions and implicit
material state. It never searches an untrusted working directory at runtime.


### Object Details reorder identity and measured controls

The native Authoring group is contextually pinned first, but the previous
Up/Down actions passed displayed indexes directly to persisted canonical
order. Actual keyboard and pointer interaction on a selected native object
confirmed a hidden unrelated order mutation. Visible group movement now
resolves both canonical identities, rejects movement across the pinned group,
and leaves its persisted slot unchanged. The pinned group is identified in
the UI; reachable group actions use measured full-size Up/Down labels and
stack when needed rather than drawing blank clipped buttons. The Scene Name
Rename action also uses its full measured label in both layout paths.
Native layout and UI tests cover valid and rejected movements, compact
headers, and unchanged canonical order. Real pointer movement at 100% and
200% updated the intended two groups only. A fresh process rendered the saved
ordering, and keyboard focus plus Enter restored the exact previous canonical
order; authored source files were unchanged. This is progressive workflow
modernization, not completion of the visual redesign or every Inspector
keyboard path.


### Integrated gameplay acceptance priorities

The native rendered store fixture is a regression scene, not a finished
commercial game. Completion of a realistic shop chapter requires these
connected, independently checked boundaries:

1. Author, inspect and reopen a coherent editable scene with actual store
   geometry, materials, collision and object provenance; preserve the
   intended final visual fidelity, not only a demonstration frame.
2. Bind explicitly authorized player input and camera to an authored
   character controller; prove walking/turning, wall/counter collision,
   reachability and jump/grounding as applicable in the actual player.
   The original standalone player used a fly camera while the existing
   global input bridge drove all available controllers. The opt-in project
   binding now selects one authored root controller and anchors the eye to
   its live physics transform; the legacy unbound mode is preserved. Native
   saved-player callback tests verify physics and player ownership. A saved
   standalone process has now verified rendered startup, camera-relative
   walking, yaw, wall collision, checkout interaction and clean exit.
   Native Linux player and rendered-route fixtures also verify keyboard-only
   look, hands-free relative mouse capture, release on admitted routes and
   modal entry, denied-route capture retention, and Escape release before
   intentional exit. Editor Play keyboard input and the exact Windows
   successor require their applicable runtime gates. Physical laptop input,
   rebinding/preferences, and full intended-scene visual acceptance remain open.
3. Prove proximity and focused interaction, inspection, collision-independent
   trigger activation, noninteractive obstruction, and intentionally hidden
   interaction proxies where supported. Do not substitute generic pointer
   selection tests for gameplay interaction.
4. Add native reusable dialogue/choice presentation and lifecycle on top of
   existing input, Audio and typed script-state authorities, preserving
   deterministic consequences and developer-chosen visibility. A dialogue
   audio bus or generic event signal is not a dialogue system.
5. Prove checkout/state changes and an explicit runtime scene transition,
   recoverable checkpoint and reentry without altering authoring originals.
   Runtime transition orchestration and automatic campaign persistence remain
   open; existing explicit script-state persistence is not equivalent.
6. Reuse the same authoring and runtime interfaces for a packaged chapter,
   including actual player input, distinct game-facing UI, records, recovery
   and accessibility verification. Gate final game acceptance on an actual
   coherent authored scene and gameplay, never on passing unit tests alone.

These priorities advance alongside measured editor presentation improvements.
The design direction is incremental modern UI/UX in the affected
workflow, not replacement of working systems or diversion from gameplay.


### Measured Object Details project command grid

The existing scene commands now have a shared measured label inventory and
responsive rows. The former nominal-width Duplicate control clipped its
label at 200% UI scale. The final short row expands the actual text and
padding requirement while retaining the other six commands and the existing
content-height reservation. Native layout coverage checks individual label
clearance, canonical command order, nonoverlap and refusal of unsupported
narrow geometry. Actual 100% and 200% viewport interaction opened and canceled
Duplicate, Move, Open and Save As; deliberate unsaved native edits exercised
New and Reload dirty-state decisions, unarmed Enter refusal, keyboard Cancel
and successful Discard restoring original topology. The authored document and
mesh bytes remained unchanged in these flows. A separate deliberate scratch
edit at 200% then exercised the actual Save pointer action, published the new
native topology while retaining previous HAMS generations byte-exact, and
restored the new topology through actual Reload. Save and path authority are
the existing actions rather than duplicate implementations.


### Gameplay interaction through invisible logic volumes

The shared nearest-bounds query formerly allowed a renderer-disabled,
noninteractive trigger to intercept a player's F ray before a real
interactive counter. The gameplay interaction filter now excludes only
noninteractive renderer-disabled logic/trigger entities; rendered blockers
still obstruct and deliberately interactive invisible proxies remain valid.
The ordinary editor picker and the physics trigger authority are unchanged.
A strict native query regression reproduced the original failure. The native
Play regression saved and reopened a real Scene Document with active physics
trigger, dispatched the actual Lua interaction through the trigger to the
counter, verified rendered blocking and deliberately interactive invisible
proxy behavior, and restored the authored state when Play ended. This is
an engine behavior gate, not proof of the entire shop chapter or dialogue
system.


### Explicit native player binding

The optional project manifest player mode binds one validated startup-scene
root Character Controller by document ID and a finite world-Y eye offset.
Legacy unbound projects remain free-fly. Native tests verify invalid or
ambiguous configuration, wrong actor identity, source state preservation,
camera-relative and pitch-independent movement, the selected controller's
live eye, and a second controller that advances physics without receiving
player movement. A saved native player callback fixture used actual engine
input records for W/yaw/F, a wall collision, an independent Lua interaction
with actor self-exclusion, and preserved project, scene and script bytes
through Stop. Independent actual production CLI `--check-project` and
`--play-project` on the combined native application rendered three draw calls
with zero budget drops, consumed twenty owned input records, demonstrated
camera-relative walking and yaw before the actor settled at a real wall,
then dispatched F to the exact authored checkout target and exited through
Escape with status zero. Native source document, manifest and Lua file hashes
and file inventory remained exactly unchanged. The standalone process uses
controlled native input records; physical mouse/window and intended full
scene visual acceptance are separate.

### Responsive viewport compass and input priority

The complete navigation overlay (including ring, labels, information strip
and marker hit geometry) now fits the allocated viewport instead of
extending beyond the scene. Projected axis anchors retain their true
orientation; overlapping marker badges are separated with leader lines so
opposite axis choices remain reachable. Existing scale and visibility
preferences are respected. Native regressions cover six orientations, both
sides, selectable scales, pointer geometry and projection/axis transitions.
Actual 100% and 200% captures exposed a second defect: the main dispatch
selected underlying geometry when clicking the compass. The pre-dispatch
pointer gate now uses the same visible compass layout and hit geometry as
drawing. Actual paired native 100% and 200% runs verified projection toggle,
opposing axis snapping, globe drag, no accidental object selection, and
successful deliberate selection outside the overlay, with all 49 authored
objects and project/mesh bytes preserved. This does not establish full
physical DPI or assistive technology conformance.

A separate measured information-strip refinement retained the compact globe
while enforcing readable control bounds and an independent multiline position
readout. The exact combined native 200% capture measured the projection
label at 60 by 20 physical pixels, versus 26 by 9 before the refinement;
median sampled glyph/background contrast was 11.57:1, with 8.36:1 while
hovered. Actual Persp/Ortho and orientation-to-position interactions produced
three nonoverlapping position lines and never selected the underlying object.
All 49 authored scene objects, original document/mesh/metadata bytes and
allocation shutdown remained intact. These are scoped sampled visual and
interaction results, not generalized accessibility certification.


### Detailed native checkout asset witness

A copied native store regression scene was extended from 49 to 67 objects.
Existing Register and Till sources were extended through native bevel and
normal extrusion; editable drawer, pull, lock, stand, inset display, keypad,
keys, scanner surround and readout geometry were authored as native meshes.
Two independently inspected 1280x720 native rendered views showed the
recognizable checkout assembly with editable materials and readable display.
Actual viewport selection identified the drawer component. A separate real
keycap face extrusion, Save and fresh process reopen changed only that
component's mesh generation (384 to 392 vertices, 312 to 320 faces) while
all 67 canonical identities, names and parents, the other 66 mesh source
paths, and all prior HAMS generations remained unchanged. This is an
editable hard-surface prototype and integration witness, not a photorealistic
or functional commercial register or a finished private game scene.


### Native dialogue runtime foundation

The shared headless runtime now provides an independent `henka_dialogue`
state machine over a copied, caller-authored UTF-8 graph with stable graph,
node and choice IDs. It validates duplicate/dangling identities, entry
reachability and possible explicit completion (cycles with exits are valid),
retains authored choice order, and emits deterministic value events for
start, choose, end and cancel. Instance revisions reject stale input even
after reentry; transitions allocate no new memory and do not mutate game
script/campaign state. The initialized output slot contract preserves an
existing live graph on a rejected replacement. The native regression suite
covers invalid graphs, ownership, allocation fault boundaries, stale actions
and a 4,096-node graph. See [dialogue runtime](dialogue-runtime.md) for the
adapter contract. A native authored dialogue asset, game-facing widgets,
input focus, audio and persistent game consequences remain separate gates;
there is no finished game conversation claim.


### Native checkout lighting and material study

A separate copied checkout witness retained all 67 object identities,
world transforms and mesh topologies and all 69 existing HAMS files. The
original scene had outdoor directional and ambient lighting despite being
inside a closed store. Native Scene Document lighting and material changes
added plausible store illumination, distinct plastic/metal/glass reflectance,
local shadows and emissive display/scanner details. Five actual 1280x720
same-camera native renders were compared; the focused checkout-light variant
made the most meaningful visual improvement without replacing geometry.
Native document save/reopen and exact prior asset preservation were checked.
The original 512-pixel local spotlight shadow sampling produced visible
stair-step aliasing on small nearby details. A subsequent phase-continuous
comparison filter on the same shadow map reduces discontinuities without
allocating a higher-resolution resource or changing shader ABI. Broader
all-light shadow quality and physical-GPU performance remain open.
This remains a stylized editable model, not final photorealism.


### Continuous local spotlight shadow comparison

The previous fixed nearest 3x3 depth-comparison sampling changed tap
coverage abruptly at fractional texel boundaries. The revised weighted
4x4 comparison kernel interpolates comparison results, not raw depth,
and is equivalent to the original 3x3 kernel at texel centers. It retains
one existing shared 512x512 D24 local map, existing world-space bias and
border behavior, with no additional shadow resource or shader interface.
An independent native OpenGL 315-sample framebuffer oracle reproduced the
old fractional-edge mismatch and passed the new comparison (maximum
normalized 8-bit quantization error 0.001961). Same-camera actual checkout
receiver crops showed approximately 83% reduction in sampled luminance
second-difference step discontinuities, with comparable average luminance
and dark shadow coverage. Alternating loaded cloud software-render samples
observed the same frame count with 1.7–3.1% CPU-time differences; physical
GPU cost is unverified. This is a scoped spotlight quality improvement,
not a claim of complete all-light renderer conformance.

### Viewport sculpt after component scaling

PR 241 at 80e3b989576390646fe61f3840b87aa445873966, tree
270e457db897899c3e310d1ff4d44a839da0f669, includes the scene registry,
authored collider policy and player travel changes. Windows run 52233029152
passed sanitizer, Release, all 225 Debug cases and packaged project playback.
Visible selected face retopology and refinement passed before the sculpt
press failed at frame 9864. The source and preview digests remained equal.

The component hotkey path keeps Scale selected. The viewport brush armed
without activating Select, so the existing input gate refused the press.
An isolated panel test reproduced that transition. After routing through
the tool setter, the panel test passed from Move, Rotate, Scale and Select.
The harness simulated UI events and the tool setter. Strict GCC syntax
passed with declaration shims for SDL in the test translation unit.
The Windows interaction test now requires Select at arm time as well as
the original preview, movement, stationary, release and history checks.

The four editor captures in artifact 18025058649 show an exterior, an aisle,
a checkout and a selected planter during editing. The layout reads as a
store blockout. Sparse merchandise, plain surfaces and a missing forecourt
service area remain visible. These images do not establish realism or
acceptance of a private game. Recheck visible sculpt and subsequent gates
on the revised source before integration.

### Bay Supply forecourt and stock verification

Parent a16789785b635de689c5f2635226600fb71cf381, tree
fd105ee0f85d0e720b6092d11ea0a01c15284d6d. Hosted run 52289600574
tests that parent and cannot certify the expanded scene.

The public fixture adds two dispenser assemblies, swept hoses with shared
rings and per-corner UV seams, protective posts and shelf stock. The
forecourt camera has its own editor capture test. Only authored root
slabs receive static boxes. The display components remain visual owners.

Cloud GCC with ASan and UBSan passed the transaction suite, including
75 objects in each of four saved views, 99 owners sharing 75 mesh files
in the capacity case, and allocation fault counts of 41, 292, 308, 192,
230 and 225. An isolated bounds query on the reopened project identified
primer, counter and both dispensers nearby and rejected each from afar.
That probe bypasses graphical mesh refinement. Hosted editor capture,
mesh picking, Play isolation, packaged behavior and visual quality remain
open for these changes. This scene is still a modeling fixture.

### Shallow and distant scene rays

On a9ad229555396336f6c89d4ada6c50878f28741f, tree
d60016e456356734880a8cbc9ee220f01b8126d2, both signs of a 0.000005
lateral direction missed a panel 2.5 units ahead. A direct ray from
2,000,000 units also missed. All three failed at the public picker.
The scene and renderer now use one slab interval with an explicit
endpoint. The unbounded picker uses the representable float distance
range. Gameplay reach and camera clipping remain separate.

Cloud GCC ASan and UBSan passed all three focused cases in normal and
headless scene builds, including availability and negative controls.
The normal build also passed exact endpoint and adjacent shorter segment
checks. Four shop bounds probes still pass. The broader local scene
suite stopped at managed prefab shader setup because the isolated engine
adapter has no asset manager. Full graphics and Windows tests remain open.

### Dense ordered stroke evaluation

Parent fc2bbfa8d5193dd9cb10995f4ac3397abeaf4331, tree
e4d252f23d0914385e36782939cd401c2de6c0e9. An explicit 16 dab stroke
failed after regional retopology of 49,152 faces. A 64 dab path on
12,288 faces also returned a limit before validating its invalid final
radius. Offline transactions now validate the supplied array and retain
one private candidate independent of path length. The interactive frame
budget still applies. Dense interactive scheduling remains open.

Strict GCC ASan and UBSan sculpt and modifier suites passed, including
exact position parity against eight shorter strokes for all 6,146
vertices. LeakSanitizer could not run under the cloud tracer. A separate
optimized 49,152 face run measured 407.099 ms CPU for 4,096 flips and
288.268 ms for 16 dabs affecting 2,465 vertices. These are single CPU
observations, not viewport latency. Windows and rendered acceptance
remain open.

### Sculpt release after a short move

On b11a729eec7b99821477c68435605d7750f1f47a, tree
a3acb47d730ac76f6c9c533720b5ac9f2b869084, a short move followed by
a stationary frame and release lost the final dab. The isolated update
handler with a controlled surface sample at x=11 recorded one sample
and zero endpoint applications. It now applies that endpoint once without
another surface query. Returning to the previous center clears it. Failed
segments restore the prior pending hit and cancellation clears it.

The selection suite passed with ASan and UBSan including 256 frame
transitions. Strict GCC syntax passed with platform declarations supplied
by the cloud harness. The isolated handler used simulated preview calls.
A real editor release and resulting mesh still require Windows validation.

### Projected paint and sculpt ownership

Parent 510c45b20c590dc47853dcbdedabe20f61059901, tree
c273131e0d8a8ec717d549e17329dc679561f388. The isolated paint control
failed four checks. Move, Rotate and Scale remained selected when
projection armed, and an armed sculpt brush could compete for the next
press. Both panels now use a shared Select transition and reject competing
gestures. Switching tools clears pending projection in the input loop.

The instrumented controls now pass all five projection cases and all
four sculpt transitions. Strict GCC syntax passed. The Windows modeling
gate now checks actual press and release, delayed paint publication,
geometry isolation, capture and undo/redo. Its result remains open.

### Public storefront glazing

Parent 1fe91d01975ee4521f27538a513892e6bf87fda1, tree
e59c13478524ccaa80ff1eaeb16aa928ffe2350e. The earlier store captures
in Windows run 52289600574, artifact 18047438719, show solid front
walls on both sides of the entrance. The fixture now has two openings
with independent glazing, piers, sills, transoms and mullions. Visible
trim has no implicit physics. Each pane has a saved static box.

The GCC ASan and UBSan transaction suite passed all four 91 object views
and the 115 owner case with 91 mesh files. A separate cloud probe loaded
the saved materials and HAMS bounds, used the saved box helper with the
owner lookup and binding isolated, and checked real physics rays. Both
panes were hit at 0.9875 metres, the entrance was clear and all four
interaction range probes still passed. Graphical blending, editor binding,
movement, Play and packaging require the updated Windows candidate.

### Paint target continuity

Parent 5a8d1a8facd044e7e3ac756ff6be7bb02e353203, tree
73e58ec5c1c5a8bf1503dd7311904a1202481036. A controlled projection probe
accepted two stale commits. A different live owner had the same entity
number and geometry revision. A deleted layer was replaced with a blank
layer at the same index. Pixel comparison alone missed both changes.

Canvas and projection gestures now check the transient paint binding,
layer index and edit revision. Successful changes and history traversal
advance that revision. No address is written to the saved project.
The isolated probe rejected both stale commits and a history round trip,
and accepted ordinary publication. The ASan and UBSan selection suite
and strict syntax checks passed. Hosted replacement layer execution
and visual acceptance remain open. The address check distinguishes
concurrent owners. Reload still relies on cancelling gesture state.

### Native scene reload ownership

Parent a3cb711ad77557b7357cefe7a5e104d34ca803fd, tree
18059b093ef0909f0cde4bc59b7f4f1970aaa03a. In an isolated check of
the editor reload preconditions, an idle paint preference blocked
reload. Armed or active projection, armed or active sculpt and active
or closing skin input could each pass the same check with painting off.
The editor now checks those operations directly. All 14 gate combinations
passed after seven failures before the repair. GCC syntax checks passed.
The probe controlled the asset controller and path lookup. Full reload
with replacement owners and interactive cancellation remains open.

### Hosted evidence and constrained gizmo movement

Windows run 52289600574 passed on a16789785b635de689c5f2635226600fb71cf381.
The temporary merge dc6c50c1dc884ea02f132fae50c1736829ed96d5 had no
file differences. Debug passed 225 tests in 542.45 seconds and Release
passed 225 in 724.46 seconds. Sanitizers, packaged tests and visible
modeling passed. The sculpt release reported one processed dab and live
preview. This establishes the press and preview repair. It does not
verify the later deferred endpoint change.

Run 52341262890 targets b534f4a480ad939293437ee220df8b09a06e7602,
tree 98bcc4c62ef778f830abbd983385d002185dfa03. On that tree a cloud
CPU buffer adapter initially leaked composite parts because it omitted
the renderer backend alias. After fixing the adapter, 12 isolated
ASan and UBSan object checks passed with zero tracked allocations
remaining, including the layer replacement case, mirrored occlusion
and component gizmo history. The 1,024 face selection behind 2,048
blocker triangles took 373.589 ms under instrumentation. The adapter
does not exercise an OpenGL context.

Three constrained movement probes failed on that parent. Orthogonal
travel snapped an off-grid position, raised a mirrored scale to the
minimum and changed uniform size by snapping a unit multiplier.
The repair preserves the starting transform at zero constrained movement.
Shared numeric snapping also rejects an unrepresentable result without
writing infinity. A decimal tie regression caught during review preserves
the existing 0.25 to 0.3 behavior on a 0.1 grid. Strict focused checks
and the full gizmo test function passed with GCC ASan and UBSan in the
cloud harness. Windows and visible input remain open for this change.

### Paused rig cancellation

Parent d3a27a943473b6a89fcaa3af42a5bc303fdb14f7, tree
c091c3c1eb6fe92952a0f140ab7240eeff188028. Moving a joint and restoring
the original pose through the previous manual preview path discarded
the paused clip cursor at tick 500. The editor now retains playback state
during provisional joint updates. Cancellation or returning to the start
restores the baseline. Acceptance leaves a manual pose. Clip mutation and
resume are blocked during the gesture. If pose restoration fails, the
last valid pose remains manual and the failure is reported.

Cloud ASan and UBSan passed the owned clip, playback and skin preview
tests with zero tracked allocations left. Checks include the paused cursor,
pose restoration, rejected clip deletion, allocation failure on first
motion and committing a manual pose. The test adapter uses CPU mesh
buffers. Windows joint pointer input and graphical playback remain open.

### Recover quads on selected faces

The regional evaluator and editor previously rejected Recover Quads.
The existing recovery pass now filters candidate pairs before ranking.
Both live face IDs must be selected. Whole mesh recovery and saved
recipes retain their original scope. No automatic conversion occurs.

GCC with ASan and UBSan passed modifier, sculpt and quad recovery tests
(including 25 rollback boundaries) and the CPU mesh adapter's object
workflow with zero tracked allocations remaining. Cases cover a partial
selection across two trapezoids, invalid IDs, triangle storage limits,
preview cancellation, apply, undo and redo. The visible editor script
now checks the sheared cube preview and cancellation. Windows execution
and visual review of that capture remain open. This operation recovers
compatible pairs only. General surface reconstruction remains open.

### Store framing and Play inspection

For b534f4a480ad939293437ee220df8b09a06e7602, Windows run 52341262890
passed Release (226 tests in 697.52 seconds), sanitizer runtime and
packaged project playback. The five captures in artifact 18069114684
show the entrance, forecourt, checkout, aisle and aisle edit. The scene
is still a blockout. The moved planter was at the left edge in the
editor and its center projected outside a 512 by 720 viewport (x -0.085).

The aisle now aims at the reopened planter. A first adjustment still
picked the rack spine. The corrected saved ray picked the planter at
3.865 m in the CPU bounds probe. Its center projects to (0.500, 0.500)
at 512 by 720 and 1280 by 720. Five near and far interaction probes
passed including the new clay planter inspection. Native transaction
tests passed under ASan and UBSan including 41 fault boundaries and
115 owners. Full Play coordinator testing and replacement Windows
captures for this change remain open.

### Projected stroke transform ownership

The editor checked the target transform between frames, but the direct
projection API accepted a second sample after the object moved 0.125 m.
Mesh and paint revisions were unchanged. The stroke now owns the world
transform used by both the editor and the API. Changed transforms reject
sampling and release without modifying pixels or advancing paint history.

The failing sample regression passed after repair. Strict GCC syntax and
12 object tests with ASan and UBSan on CPU buffers passed with zero live
tracked allocations. The instrumented 1024 face occlusion case took
284.948 ms. Windows run 52341262890 passed visible modeling on the earlier
b534f4a4 candidate. It does not cover the new stroke guard.

### Direct paint palette and layer clearing

The optional palette exposes the existing 16 ink values by name and
marks the active one. The original cycling control remains available.
Clear Layer uses the normal reversible pixel commit. It leaves other
layers in place, skips hidden layers and records no edit for empty tiles.

GCC strict syntax and the modeling selection suite passed with ASan
and UBSan. A control harness exercised all 16 choices, capture release,
clear, undo and hidden protection. The suite also checked allocation
failure, no change on a second clear and paint serialization. Actual
pointer input, DPI layout and Windows palette capture remain open.
The Windows workflow now requests separate modeling image retention
for visual review and requires the existing forecourt capture.

### Native lighting recovery and reference evidence

The integrated candidate under review is 52b68834319a03ab8fff749a7af26047f235c51e,
tree 18629dbd717c7256ea2d9ea421b9eb7bf7dd75ea. Windows run 52399846705
tested a merge with identical contents. Debug passed 226 tests in
1005.21 seconds, Release passed 226 in 908.20 seconds and sanitizers
passed 155 in 204.39 seconds. All 42 modeling PNG hashes in artifact
18096637295 matched the log. The five store frames show a blockout.

The production IBL reference path still used a window capture. Branch
commit 5b94d5dde012563bd2ac2bf5bb50efe76e38b4f2 now requests the existing
native framebuffer and checks two views. A smooth synthetic trough had
a center to shoulder ratio of 0.674 but local contrast of only 5.13.
The compact dark injection raised local contrast to 54.13. The Windows
detector tests and both real renders need independent verification.
The earlier CI pass does not cover these changes.

### Native reference verification

Run 52412405909 failed because the checker used desktop positions on
borderless frames. Run 52413505437 passed the controls and both native
views at 2d1ec13c3f921ff6eaacf005bbcdcf4afd89113b, tree
eb64f121f27432f58a024700c653df569e9e5f86. Artifact 18100216013 contains
the same PNG bytes as the failed run. Camera projection corrected the
sample positions without changing thresholds. Both images resolved
nine subjects and eight adjacent steps with zero localized defects.

| View | Ladder range | PNG SHA256 |
| --- | ---: | --- |
| Wide | 42.80 | 3728911b524012c5949f2a04b5fcf415a0d57f009c2f2c4e04554dd728bf5f10 |
| Close | 32.71 | c37de2bcc3516cd830155e25cf1d1d33be3591f64fb9f6ddf68f31213fe6b8a6 |

These are Windows software OpenGL references. Hardware acceptance,
scene realism and integrated branch validation remain separate.

### Reconciled authored route, physical door and rig light work

The previously reviewed local route and physical-scene work was recovered
on top of the consolidated native modeling candidate. Nine archived source
patches reapplied cleanly; the tenth (rig spotlights) conflicted only in the
player call-site context after door-State configuration. Both functions are
retained, in order, before restoring the destination checkpoint. Thirty of
34 reviewed v53 postimage blobs are byte-identical; the remaining four
preserve current scene selection revisions, current test registrations and
current validation history. The v32 oriented-box and v33 hinged-door
serialization extensions, orbital sweep, door-State rehydration, actual
camera route, visual rig and attached authored spotlights have their prior
strict native tests restored; the old formats are preserved when features
are not used. No project-specific scene or asset is included in this work.

The recovered Linux headless build passed all 112 registered tests, and
focused real OpenGL tests for route travel, rig/spotlight rendering, player,
scene document, play session and project routes passed. Documentation
truth and repository hygiene passed. The local graphical build uses SDL
Offscreen and Mesa software OpenGL with KTX2 disabled for this validation
scope only. Exact full integrated platform and desktop acceptance remain
required; these results do not establish physical vehicle simulation or
production-game completion.

### Project-scoped material textures

This batch descends from the rendering and source-integrity reconciliation
`231207b843d3dff2108bab6cabac09f0895e2898`. A native material with a
valid texture saved beside the project failed in a fresh process because
the manager opened the relative path under the executable's asset base.
The public-safe regression reproduced a real source failure with a
two-pixel image, not a mocked loader.

Project material definitions and scene overrides now resolve present
project files through the shared texture manager. Root, canonical relative
path and descriptor distinguish cached sources. Missing project files
retain legacy engine-base compatibility; a previously scoped source does
not silently rebound to another root. The file preflight rejects unsafe
descendants, and the retained source root is used for reload, fallback
retry and residency reads. Alternate spellings of the same trusted
directory (including the executable directory and the working-directory
relative spelling used by an external consumer) retain the original
texture owner; physically different project directories remain separate.
Asset Browser selection resolves the exact metadata row without reopening
a different semantic texture. Material
save and cached-definition reuse reject a source that cannot be
reconstructed in the destination project scope.

The native Linux Release build and strict compiler checks passed. The
focused real Mesa OpenGL suite exercised distinct project roots sharing
a filename, reload and failed reload identity, fallback retry, material
save, and cache identity. The adjacent material and texture transaction
tests passed; two actual game-authoring material-instance Save/Open
tests (engine-base and project-root override) passed with clean tracked
memory shutdown. Windows integration, visual desktop interaction, and
cross-platform residency acceptance remain open.

This does not make arbitrary concurrent filesystem mutation safe or
complete portability for external mesh, audio or other dependencies.
The legacy scene override format stores paths but not arbitrary texture
descriptors; exact descriptor round-trips require a separate compatible
format extension. No private scene content or assets are included.

### Polygon sculpt source preservation

On base ef2e422d3338a6c32bb3bdc1531ebb7f2084d0f3 the four quad
fixture was rejected before the first brush dab. The sculpt transaction
now retains each logical corner loop, weights its incident normal once
per vertex, and borrows the renderer's triangulation for local collapse
and winding checks. Smoothing and feature protection follow authored
edges, including seams. A triangle retains its existing normal arithmetic.

The strict GCC C17 ASan and UBSan suite passed its existing triangle
tests, a two dab quad deformation, exact single dab equivalence and a
concave five corner in-plane edit. All 47 injected allocation failures
on that n-gon recovered without a mutation or tracked allocation leak.
The same test evaluated three render triangles and reopened HAMS with
identical edited coordinates and corner UVs.

A scoped native Linux offscreen OpenGL test linked the sculpt change
with the exact 231207b843d3dff2108bab6cabac09f0895e2898 engine
libraries and exercised the existing screen-segment preview, material
mesh publication, commit, undo and redo on a quad grid. It passed and
engine shutdown reported no tracked allocations. No physical pointer
or screenshot acceptance is claimed. Folded or inverted render
triangles remain rejected, including concave nonplanar surfaces for
which the current tessellation cannot supply a valid local interior.
General remeshing, all tools on dense surfaces and independent
integrated Windows acceptance remain open.

### Dense projected painting

Base ef2e422d3338a6c32bb3bdc1531ebb7f2084d0f3. A brush segment previously
walked every face for every pixel. The segment now borrows the existing
selection acceleration code and owns its index only until the segment
ends. Exact triangle order, UV interpolation, per sample scene visibility
and the ordinary source walk remain authoritative.

A focused GCC C17 ASan and UBSan harness projected 144 pixels across
4096 quads. Three CPU timings in milliseconds were 2325.731, 2513.265
and 2543.185 before the change and 52.045, 34.284 and 44.514 after it.
Every final stroke matched the individual ray reference byte for byte
and tracked allocations returned to zero. This isolated benchmark used
an unobstructed visibility adapter. LeakSanitizer was disabled because
of process tracing. These timings exclude scene occlusion and GPU work.

The native dense editor test now compares a 1024 face stroke against
144 individual samples, restores a foreground mesh and checks that no
texels change through it. Strict GCC syntax checks passed with the
pinned SDL headers. Windows execution, pointer latency and visual
acceptance remain open.

### Fractional stride verification

The player test covers loop wrap, invalid fractions, output rollback and fade promotion. The Play session test compares a linear root track with accumulated grounded distance. The editable gait fixture supplies the graphical path. Remaining gates include turn contact, slope placement, first person visibility and representative hardware.

The native geometry fixture also accepts --save-rotated-gait DIR. Reopen with --check-gait DIR CAPTURES. A quarter turn on the authored actor must not rotate the controller travel twice. Check world hip facing during steady forward and right travel. This tests orientation independently of contact quality.

Use --check-equipment-gait DIR CAPTURES on the rotated fixture to verify an independently rooted equipment joint. Its offset and basis must follow the same heading as the hips. The unweighted anchor verifies native joint queries only. Skinned garments and rendered props require separate coverage.

### Native controller ownership

The staged skin palette supplies both deformation and actor joint queries. The optional influence mask affects reuse only. The gait fixture covers repeated Play, allocation failure, query stability and retry. Exit from running, paused, stepped and stopped sessions must preserve authored files and retire both scenes. Check the shutdown allocation report independently of process memory. Planted contacts in bends and transitions, clothing and hardware acceptance remain open.

### Support relative movement

Character controller coverage includes a translated quarter turn with and
without finite movement response and disposal of the supporting body.
Play session coverage includes a kinematic scene floor, stationary rider,
perpendicular walk, Stop and restart. Compare measured relative travel
and heading with scene displacement. Per foot contact through braking,
moving stairs, rendered production characters and hardware remain open.
