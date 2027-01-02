<p align="center">
  <img src="assets/branding/henka_engine_lockup.png" alt="Henka Engine" width="360">
</p>

# Henka Engine

Henka Engine is an early-stage open-source C17 game engine and integrated
development workspace. It has a native 3D runtime/editor path, terrain,
rendering, physics, Audio foundations, modeling and content authoring,
asset/material workflows, persistence, external-project support, and existing
2D runtime and camera-side 2.5D foundations.

> **Project status:** Henka is an early-stage engine with integrated 3D and bounded 2D runtime foundations. Current work prioritizes visual and physical fidelity, advanced sky and weather, native modeling, and complete 3D game-authoring workflows, while the remaining 2D product integration advances on the shared foundations. First-class 2.5D will compose the mature shared systems. The repository's Sandbox is the engine sample and QA target. Games built with Henka live in separate repositories.

## At a glance

| Area | Current direction |
| --- | --- |
| Language | C17 |
| Primary validated platform | 64-bit Windows |
| Planned desktop platforms | Linux 64-bit, then macOS |
| Current renderer backend | OpenGL |
| Future renderer direction | Vulkan / Direct3D 12 / Metal through backend isolation |
| Editor | Native integrated workspace |
| Game project boundary | Separate external projects supported through validated templates |
| Dimensional roadmap | Complete 2D and remaining 3D workflows → integrated 2.5D |
| License | MIT |

Integrated authoring is underway alongside runtime and workspace hardening. The
current validated development and packaging path targets 64-bit Windows with
MSVC, CMake, PowerShell, SDL3, and the OpenGL renderer backend. Linux 64-bit and
macOS are planned desktop targets. Platform support requires build, test,
runtime, packaging, and external-project validation.

## Highlights

- C17 runtime architecture with renderer-independent `henka_runtime`
- Native editor/workspace with docked and detached tools, bundled Atkinson
  Hyperlegible typography, and a persisted global 100/125/150/200% Editor UI
  Scale
- Camera-driven Scene View Compass with snap, orbit, projection, and persisted preferences
- glTF/GLB scene and PBR material workflow plus bounded OBJ loading
- Integrated Object/Vertex/Edge/Face authoring with stable mesh-element identities
- Transactional topology operations, UV foundations, and bounded undo/redo
- Terrain streaming, editing, persistence, material layers, and collision ownership
- Bounded rigid-body physics with Sandbox inspection
- Bounded game-audio foundation with buses, spatial emitters, scene/Play integration, SDL3 output, and external public-API validation
- Scene-owned 2D sprites, ordered GPU submission, tile layers, fixed-tick animation and planar physics foundations
- Procedural sky, deterministic weather tracks and approximate astronomical clock foundations
- Perspective, side, top-down, and isometric 2.5D camera foundations
- Headless/dedicated-server and external-project template foundations
- Provenanced, packaged Windows Sandbox builds

> **Support Henka Engine** — Development is supported through GitHub Sponsors.
> Use this repository's Sponsor button or read [SUPPORT.md](SUPPORT.md) for
> details.

## Capability matrix

| Area | Current status | Supported scope / highlights |
| --- | --- | --- |
| Core runtime | Available | Current C17 runtime APIs, bounded validation, and generation-checked scene identities |
| Renderer | Available (Unhardened) | Current OpenGL path, Solid/Material Preview/Rendered policies, and PBR foundations |
| Scene and camera | Available (Unhardened) | Current 3D entities, input actions, framing, gizmos, Compass, and 2.5D camera presets |
| Editor workspace | In Progress | Docked/detached panels, responsive controls, numeric World Transform Inspector, bounded hierarchy controls, bundled Atkinson typography, and persisted global Editor UI Scale |
| Modeling and authoring | Available | Bounded product-native Object/Vertex/Edge/Face modeling, topology operations, UV, persistence, and HAMS workflows |
| Assets and materials | In Progress | Current glTF/GLB and OBJ loading, manager-owned dependencies, and validated instances |
| Terrain and world | Foundation | Current bounded four-layer terrain, streaming, edits, LOD, persistence, and collision paths |
| Physics | Available | Bounded current rigid-body v1: fixed-step static, dynamic, and kinematic bodies; sphere, upright capsule, axis-aligned box, plane, bounded heightfield, and bounded static triangle-mesh colliders; contacts, events, raycasts, failure-safe replacement, and authored configuration |
| 2.5D | Foundation | Camera-side foundation: perspective/side/top/isometric workflows and orthographic zoom |
| Networking/server | Foundation | Current renderer-free runtime, dedicated host, and bounded Terrain authority paths |
| External projects | Foundation | Current separate game/server templates with Windows validation |
| Game authoring | Foundation | Persistent scene names; New Scene; Save/Save As; Open with a refreshable, paginated project `.hscene` catalog with live path filtering and manual relative-path entry; move saved scenes to unused project-relative paths with manifest rollback; duplicate saved scenes without changing the active scene; delete a selected inactive, non-startup saved scene after confirmation; choose the project startup scene independently from Open Scene; Reload; Save/Discard/Cancel for dirty scene, Terrain, and project startup-scene settings during transitions and window close; isolated runtime Play scenes |
| Prefabs | Available | Bounded reusable `.hprefab` capture/save/load/update, editor Create/Place/Update From Selected/Apply/Revert/Unpack/Delete workflow, durable supported instance overrides, and packaged/external public-API proof |
| 2D | Foundation | Scene-owned sprites, explicit GPU submission, camera helpers, HAG2 animation graphs, H2TM tile layers, planar controllers, convex rigid-body simulation and H2PW checkpoints; complete editor, Play and package workflow remains open |
| Audio | Available | Bounded resident/streamed PCM WAV, Ogg Vorbis, MP3, and FLAC playback, fixed voices, bus gains, entity spatialization, deterministic stereo PCM mixing, authored listener/editor controls, supported Lua/HenkaScript controls, and caller-pumped SDL3 output/recovery |
| Scripting/behaviors | In Progress | Current bounded HenkaScript/Lua lifecycle adapters, Scene Document binding, Play dispatch, persistence, and cross-language events |

### Status meanings

| Status | Meaning |
| --- | --- |
| **Foundation** | Core architecture exists; the category remains incomplete. |
| **In Progress** | Substantial implementation exists; major functionality remains. |
| **Available (Unhardened)** | The functional category is present; hardening or validation remains. |
| **Available** | The category is functionally complete and hardened for its stated scope. |
| **Planned** | Meaningful implementation has not yet begun. |

The maintained status ownership and authoritative detailed sections are recorded
in [docs/capability-statuses.tsv](docs/capability-statuses.tsv) and
[docs/current-capabilities.md](docs/current-capabilities.md).

## Editor and development workspace

The Sandbox provides a native workspace for Scene View, utilities, object
inspection, physics QA, materials, terrain, authoring, and layout tools.
Workspace interaction guards prevent conflicting tab drag, panel drag,
resize, and topology operations. Layout undo/redo is unavailable during
active conflicting interactions; cancelled or interrupted tab extractions
restore their original topology rather than adding unintended history.
A read-only interaction status API exposes current editor-side ownership
and valid layout-history actions for diagnostics. See [workspace interaction
rules](docs/ui.md) for details.

The Compass is an integrated viewport instrument that tracks the active camera,
supports axis snapping and orbit drag, and exposes
projection and info-strip controls. Detailed controls are in
[docs/help/sandbox3d.md](docs/help/sandbox3d.md) and
[docs/editor-controls.md](docs/editor-controls.md).

## Game-engine runtime

Henka is not only a modeling application. Its runtime includes scenes/entities,
camera and input actions, asset management, rendering, physics, terrain,
persistence, and a renderer-independent headless boundary. The Sandbox provides
bounded scene authoring with New Scene, Save/Save As, Open, live-filterable
project scene catalog, Move Scene, Duplicate Saved Scene, Delete Scene for an
inactive non-startup scene after confirmation, project startup-scene selection, Reload,
Save/Discard/Cancel protection for scene and startup-setting changes during
transitions and window close, and isolated Play sessions.
Broader project-wide dirty-state protection, scene and project management,
organization, gameplay authoring, character movement, scripting workflows, and
project serialization remain in progress or planned as described in the
capability matrix. Audio provides a bounded headless runtime, graphical Sandbox
client output, camera/listener integration, editor authoring, persistence, and
supported scripting controls.

## Modeling and content authoring

The completed bounded Modeling scope includes:

- Object, Vertex, Edge, and Face workflows
- Component selection, connected selection, bounded edge-loop selection, and soft movement
- Transform, orientation, pivot, and axis-constrained editing foundations
- Stable vertex/edge/face identities and connectivity queries
- Face winding flip, extrude, connected face-region extrusion, inset, bevel-ring, face subdivision, selected-face deletion, UV projection, uniform face UV scaling, bounded UV-island scaling/packing, and undo/redo
- Native editable source persistence and imported-object Make Editable
- Validated material-region and supported PBR material-instance editing

The following later capabilities remain outside this bounded Modeling scope:

- broader topology and automatic UV unwrap beyond the documented supported cases;
- texture painting, rigging, and animation authoring;
- production-quality showcase asset creation;
- broader scene/project serialization and source export.

See [docs/authoring-mesh.md](docs/authoring-mesh.md) and
[docs/showcase-assets.md](docs/showcase-assets.md).

## 2D runtime and experimental workbenches

Henka provides bounded native XY camera and sprite rendering APIs, fixed-tick animation, tile-layer operations and planar collision/rigid-body simulation. Sprite components share canonical scene transforms and identities. H2TM tile layers, HAG2 animation graphs and H2PW world checkpoints are explicit data formats. The staged v27 Scene Document adds H2TM/H2TS references, an optional player component, authored camera profiles, repeating parallax, static per-fragment lighting, bounded sprite particles and independent HAG2 sprite animation. An opt-in 60 Hz Play session integrates static collision, an optional HAG2 graph, triggers and camera following. The follow-on staging candidate adds runtime-bound convex bodies, independent controllers, bounded swept-clearance navigation, post-commit behavior dispatch and event-driven resident audio cues; Additional staged presentation features include deterministic camera shake/zoom, moving point lights and shadow blockers, sampled soft shadows and attached/world-space particle origins. The physics follow-on stages prescribed convex kinematics, coupled controller/rigid-body collision, authored initial H2PW world and controller bindings, H2PW v4 directional one-way convex collision, translating platform support, swept trigger observation and transactional physics authoring commands. The focused physics workbench adds kinematic velocity controls, one-way surfaces and initial-world export. Rotating support inheritance, broader crush response, authored presentation bindings, integrated production physics authoring UI, complete production editor and native acceptance remain open. Optional animation and physics workbenches support focused authoring experiments; the normal Sandbox is not yet a complete 2D editor. See [2D foundations](docs/2d-foundation.md) and [build instructions](docs/building.md#optional-native-workbenches).

## Terrain, world, and 2.5D

Terrain provides bounded region persistence and streaming, four-layer material
data, resident render/physics owners, sculpt/paint commands, collision patches,
LOD transitions, and edit history.

The current 2.5D foundation is camera-side:

- Perspective
- Side
- Top-down
- Isometric
- Orthographic zoom

These presets are available within the 3D editor. Dedicated 2D sprite, texture-region, animation, camera and physics foundations are implemented separately. Integrated 2.5D rendering, layered depth, parallax and movement constraints remain open. See [docs/terrain.md](docs/terrain.md)
and [docs/roadmap.md](docs/roadmap.md).

## Platform direction

The current validated platform is 64-bit Windows.

Planned desktop support includes:

- Linux 64-bit with a validated native build, test, runtime, packaging, and external-project path;
- macOS after the portable runtime/platform boundary and renderer abstraction are ready for a Metal-oriented path.

Renderer backend direction is:

- Windows: OpenGL today, with future Vulkan and Direct3D 12 support;
- Linux: Vulkan as the preferred modern backend, with OpenGL retained where practical;
- macOS: Metal as the intended native modern backend.

See [docs/platform-support.md](docs/platform-support.md) for the platform validation contract.

## Getting started

### Prerequisites

- 64-bit Windows
- Visual Studio with C/C++ build tools
- CMake
- Network access on the first configure unless the pinned dependencies are already cached

### Build and test

```powershell
git clone <repository-url>
cd HenkaEngine
.\scripts\build_windows.ps1 -Configuration Debug
.\scripts\test_windows.ps1 -Configuration Debug
```

The detailed build, dependency, headless, Release, and package instructions are
in [docs/building.md](docs/building.md).

### Run the Sandbox

```powershell
.\scripts\run_sandbox3d.ps1 -Configuration Debug
```

### Create and run a package

```powershell
.\scripts\package_sandbox3d_windows.ps1 -Configuration Debug
.\scripts\run_packaged_sandbox3d_windows.ps1
```

The run-ready package is stored beneath the project-owned sibling `_local`
directory at `packages/<checkout-key>/HenkaSandbox3D/`. The validation helper
`Get-HenkaPackageRoot` resolves the exact path. It contains the executable,
assets, offline help, package identity, and local user settings when present.
Packaging and recovery rules are documented in
[docs/package-provenance.md](docs/package-provenance.md).

## Using Henka from another project

Henka keeps engine code and samples separate from actual games. Put game-specific
assets, scenes, saves, scripts, and private content in another repository. The
starter projects under `templates/` demonstrate the public runtime boundary:

```powershell
cmake -S . -B build -DHENKA_ENGINE_DIR="C:/Path/To/HenkaEngine"
.\scripts\test_external_game_template_windows.ps1
```

The external server template links only `henka_runtime`. The external game
template exercises bounded public runtime and authoring paths, including the
current public Audio workflow. Complete game project serialization remains future work. See
[docs/external-game-projects.md](docs/external-game-projects.md).

## Documentation

[Browse documentation by task](docs/README.md) for editor users, game authors, and contributors.

### Start here

- [Detailed current capabilities](docs/current-capabilities.md)
- [Engine completion matrix](docs/engine-completion-matrix.md)
- [Roadmap](docs/roadmap.md)
- [Dimensional expansion roadmap](docs/roadmap-next-phases.md)
- [Architecture](docs/architecture.md)
- [Building and validation](docs/building.md)
- [Documentation presentation standard](docs/documentation-style.md)
- [Platform support](docs/platform-support.md)

### Subsystems and workflows

- [Runtime foundations](docs/runtime-foundations.md)
- [Native dialogue runtime and UI](docs/dialogue-runtime.md)
- [Native authored dialogue assets](docs/dialogue-asset-format.md)
- [Standalone project dialogue bindings](docs/dialogue-project-play.md)
- [Native dialogue script consequence bridge](docs/dialogue-script-bridge.md)
- [Identity-bound script-state restart checkpoints](docs/script-state-restart-checkpoint.md)
- [Standalone project progress](docs/project-player-progress.md)
- [UI and workspace](docs/ui.md)
- [Model loading](docs/model-loading.md)
- [Terrain](docs/terrain.md)
- [Physics](docs/physics.md)
- [2D runtime and authoring foundations](docs/2d-foundation.md)
- [2D animation graph assets](docs/animation2d-asset.md)
- [Advanced sky and weather](docs/advanced-sky-weather.md)
- [Audio runtime](docs/audio.md)
- [MCP QA harness](docs/mcp-qa-harness.md)
- [Editor controls and Sandbox help](docs/editor-controls.md) · [offline help](docs/help/sandbox3d.md)
- [External game projects](docs/external-game-projects.md)
- [Showcase asset provenance](docs/showcase-assets.md)
- [Rendering realism](docs/realism.md)
- [Branding](docs/branding.md)
- [Repository integrity](docs/repository-integrity.md)
- [Contributing](CONTRIBUTING.md)

## Current limitations

The supported scope for each capability row is stated in its matrix cell above.
Current status applies to that stated scope. Open work inside the stated scope
continues to affect status.

- Henka and its editor are early-stage; the native workspace is not a complete production editor.
- First-class 2D and first-class 2.5D, broader scripting/behavior authoring, full character-controller movement,
  advanced physics outside the bounded rigid-body v1 scope, broader renderer backends, mature Game/Play workflows, and
  advanced audio effects/occlusion remain unfinished. A bounded dynamic-body
  character-controller foundation is available, including contact-aware planar
  sliding, supported walkable-plane traversal, and bounded kinematic-platform
  motion inheritance; capsule sweep, advanced slope traversal and response,
  and step-offset behavior remain open.
  Slope-aware grounding classification is available.
- Broader scene/project serialization and hierarchy organization beyond the
  current bounded parent/unparent/reparent workflows remain open. Texture
  painting, automatic UV unwrap, rigging, animation, and several advanced
  topology tools also remain incomplete.
- The Giraffe and Rocket are deterministic imported/generated reference assets
  maintained by the repository. They exercise current import, material,
  editing, persistence, packaging, and rendering workflows when explicitly
  loaded by showcase or regression paths. They are not ordinary startup content
  and do not establish complete arbitrary production-asset authoring coverage.
- Editor feel, detached windows, terrain corners, rendering, and modeling quality
  remain active quality areas.

The detailed boundary inventory is maintained in
[docs/current-capabilities.md](docs/current-capabilities.md), with subsystem
contracts owned by the linked documentation above.

## Roadmap

The current focus is a practical native game-authoring workflow with convincing visual and physical fidelity. Advance lighting, weather, materials, native modeling, animation, and the remaining content/gameplay dependencies, with applicable programmatic harness access and exact executable evidence. Continue closing the 2D editor/runtime/persistence/package boundary in parallel. Keep existing workflows and regression evidence intact. See the [completion matrix](docs/engine-completion-matrix.md) and [roadmap](docs/roadmap.md) for remaining acceptance requirements. Integrated first-class 2.5D remains a later closure goal.

## Support Henka Engine

Henka sponsorship supports development time, testing, documentation, examples,
packaged builds, asset workflow work, and future workspace/tooling work. Use the
[GitHub Sponsors page](https://github.com/sponsors/bconnell) or this repository's
Sponsor button.

Sponsorship is voluntary support. Feature priority, private support, guaranteed
response times, ownership, project-direction control, and alternate licensing
are outside sponsorship terms. Feature decisions remain based on stability,
maintainability, scope, and usefulness to the wider engine. See
[SUPPORT.md](SUPPORT.md) for the full terms and other ways to help.

## Compliance and accessibility

See the [compliance and accessibility status](docs/compliance-and-accessibility.md) for release controls, current accessibility evidence, open gates, security reporting, licensing and package provenance.

## License

Henka Engine is available under the [MIT License](LICENSE).
