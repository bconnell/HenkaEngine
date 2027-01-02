# Building Henka Engine

## Project-owned generated storage

Henka development scripts keep generated state beneath the canonical
repository's sibling `_local` directory, shared by its worktrees. The shared resolver in
`scripts/henka_script_common.ps1` owns these locations:

- builds and test fixtures: `_local/bld/<compact-build-key>/`;
- packages: `_local/packages/<checkout-key>/<package-name>/`;
- evidence: `_local/evidence/<checkout-key>/`;
- exact candidates: `_local/exact-candidates/`;
- new development worktrees: `_local/worktrees/<name>/`;
- short-lived temporary validation: `_local/temporary/`.

Use `Get-HenkaBuildRoot`, `Get-HenkaPackageRoot`, `Get-HenkaEvidenceRoot`, and
`Get-HenkaExactCandidateRoot` rather than inventing another scratch root.
Explicit generated paths are kept beneath the repository-owned `_local`
directory. Existing historical `build/` and `out/` directories are not used as
the default location for new validation output.

> **Current validated development path:** Windows 64-bit with Visual Studio 2022, MSVC, CMake, and PowerShell 5.1-compatible scripts.

This page covers normal development builds, tests, packaging, visual evidence, external-project validation, and headless/server builds.

## Contents

- [Requirements](#requirements)
- [Normal development build](#normal-development-build)
- [Renderer-free runtime build](#renderer-free-runtime-build)
- [Dedicated server build and package](#dedicated-server-build-and-package)
- [Tests](#tests)
- [Optional native workbenches](#optional-native-workbenches)
- [Run the Sandbox](#run-the-sandbox)
- [Package the Sandbox](#package-the-sandbox)
- [Visual evidence](#visual-evidence)
- [Packaged validation](#packaged-validation)
- [External project validation](#external-project-validation)
- [Manual CMake commands](#manual-cmake-commands)
- [Generated output and runtime assets](#generated-output-and-runtime-assets)

## Requirements

Install or provide:

- Visual Studio 2022 with C and C++ build tools;
- CMake on `PATH` or available through the Visual Studio installation;
- network access during the first configure when pinned dependencies are not already cached locally.

Henka first checks the current build's `_deps/` directory, then the verified shared source cache at `_local/dependencies/fetchcontent/`. A source is reused only when its Git origin, clean checkout, and `HEAD` match the immutable repository and commit declared by the current `CMakeLists.txt`. An explicitly supplied `-DependencyRoot` remains isolated from the shared cache; `-NoLocalProviders` disables both local sources and the shared cache. If no verified source is available, CMake retains its pinned network-capable FetchContent fallback.

Only dependency source checkouts are shared. Each checkout keeps its own CMake build and generated dependency outputs, so Debug and Release can reuse one multi-configuration build root without sharing binaries across worktrees.

The top-level project applies bounded Visual Studio path hardening for clean-clone builds. The KTX dependency also enables Git long-path handling inside its own clean clone. Machine-wide Git or MSBuild path changes are not required for the normal supported path.

### MSVC runtime policy

MSVC multi-config builds use one DLL CRT policy across Henka and the pinned KTX-Software dependency:

| Configuration | CRT |
| --- | --- |
| Debug | `/MDd` |
| Release | `/MD` |

This keeps KTX application-owned buffers on the same Windows heap as Henka and its test consumers. Rebuild stale binaries after changing configuration or updating dependencies.

## Normal development build

From the repository root:

```powershell
.\scripts\build_windows.ps1
```

The script configures and builds into the path returned by `Get-HenkaBuildRoot`.

### Generated roots

The project-owned generated roots are beneath `_local/`. Historical checkout-local
`build/` and `out/` directories are legacy output locations; new validation does
not use them as its default storage roots.

Stable validation scratch roots include:

```text
_local/bld/<compact-build-key>/tv/external_game_minimal/
_local/bld/<compact-build-key>/tv/external_server_minimal/
_local/bld/<compact-build-key>/test_tmp/terrain-process-integration/
```

The validation scripts reuse these roots and retire old generated validation trees. Newly created persistent validation roots carry a `.henka-generated.json` marker with their owner, source commit, purpose, configuration, retention class, and cleanup condition. Inspect generated-output bounds with:

```powershell
.\scripts\check_generated_output_lifecycle_windows.ps1
```

The check fails when generated-tree growth violates the repository's bounded output policy.

Use the repository-native lifecycle manager to inspect approved generated roots or
retire one exact, marked candidate after its proof is consumed:

```powershell
.\scripts\manage_generated_artifacts_windows.ps1 -Mode Report
$candidatePath = (Read-Host "Enter one exact marked candidate path shown by Report").Trim('"')
.\scripts\manage_generated_artifacts_windows.ps1 -Mode DryRun -CandidatePath $candidatePath
.\scripts\manage_generated_artifacts_windows.ps1 -Mode Cleanup -ConfirmNoActiveProcess -CandidatePath $candidatePath
```

Report mode preserves unmarked roots as `UNMARKED`. Dry-run and cleanup require
one exact candidate under an approved `_local` generated root, a valid marker, no tracked files,
no reparse-point path, a non-active cleanup-eligible retention class, and an
explicit confirmation that no active process uses the candidate. The manager
never removes an approved root itself or an unclassified path. Validate this
contract with:

```powershell
.\scripts\test_generated_artifact_lifecycle_windows.ps1
```

### Evidence retention

Visual capture output defaults to `_local/evidence/<checkout-key>`. Capture runtime copies
under `_local/temporary/visual-evidence-runtime-*` are temporary and are retired by
the capture script after each run. If operating-system or security controls block
that exact cleanup, the path is preserved as a protected remainder for later
classification; the workflow does not bypass those controls.

Evidence is temporary by default. Retain a representative set when needed for
maintainer review, visual assessment, integration validation, or diagnosis.
Use the project-owned evidence directory for retained captures. After a result is classified and
protected by source, tests, and regressions, retire disposable output with the
lifecycle manager using one exact marked candidate path. Unmarked paths remain
preserved until their ownership and retention purpose are established.

## Renderer-free runtime build

The normal client build produces the graphical compatibility target `henka` and the Sandbox. The renderer-independent public runtime is `henka_runtime`.

Validate a runtime-only configuration with:

```powershell
. .\scripts\henka_script_common.ps1
$repoRoot = (Resolve-Path .).Path
$buildRoot = Resolve-HenkaLocalPath -RepositoryRoot $repoRoot `
  -Path (Join-Path (Get-HenkaBuildRoot -RepositoryRoot $repoRoot) "headless")
$cmake = Get-HenkaCMakePath
$ctest = Get-HenkaCTestPath
& $cmake -S . -B $buildRoot `
  -DHENKA_BUILD_CLIENT=OFF `
  -DHENKA_BUILD_DEDICATED_SERVER=OFF `
  -DHENKA_BUILD_EXAMPLES=OFF `
  -DHENKA_ENABLE_KTX2_TRANSCODER=OFF

& $cmake --build $buildRoot --config Debug --target henka_headless_runtime_tests
& $ctest --test-dir $buildRoot -C Debug -R henka_headless_runtime_tests --output-on-failure
```

This path validates the renderer-free runtime boundary used by dedicated-server and headless consumers.

## Dedicated server build and package

The dedicated server is a renderer-free C17 network host. It includes bounded command-line/configuration input, fixed-tick physics, Terrain snapshot recovery, a bounded physics-resident Terrain collision rebuild path, loopback message handling, transactional smoke persistence, and graceful client shutdown.

ENet is fetched at the pinned commit recorded in [architecture.md](architecture.md). Its license is included at `third_party/licenses/enet.txt`.

For Linux development builds, the pinned ENet dependency uses its upstream platform configuration, including receive-message truncation detection. Its Unix implementation uses the dependency-local C extension mode; Henka and its tests retain strict C17. The Linux-only `henka_enet_transport_boundary_tests` uses an ephemeral loopback socket to reject an oversized datagram and verify that a subsequent valid datagram still arrives intact. This is a scoped development regression, not a Linux packaging or release-support claim.

### Create the deployment package

```powershell
.\scripts\package_dedicated_server_windows.ps1 -Configuration Release
.\scripts\check_packaged_dedicated_server_windows.ps1
```

The package is written beneath the project-owned local package root returned by
`Get-HenkaPackageRoot`:

```text
_local/packages/<checkout-key>/HenkaDedicatedServer/
```

It contains the renderer-free server, sample configuration, server documentation, provenance, and an operator-owned `save/` directory.

Graphical assets, SDL client runtime, OpenGL UI content, and KTX tooling are outside this package.

### External server template

`templates/external_server_minimal` is a C17 consumer that links only `henka_runtime`.

Validate it with:

```powershell
.\scripts\test_external_server_template_windows.ps1
```

Use `-NoLocalProviders` to force the normal pinned ENet FetchContent path.

### Terrain process integration

Run the bounded multi-process Terrain authority test with:

```powershell
.\scripts\test_terrain_process_integration_windows.ps1
```

The test launches the dedicated server and two independent runtime-only clients. It verifies accepted and stale edits, late-observer bootstrap, resident-region checksum convergence, reconnect behavior, server restart, and exact committed revision recovery.

Repeat the bounded scenario with fresh processes and isolated save roots:

```powershell
.\scripts\soak_terrain_process_integration_windows.ps1 -Iterations 3
```

The soak covers repeatability and cleanup for the current resident-region contract. Production-scale multiplayer capacity and relevance-driven multi-region orchestration remain future work.

## Tests

Run the normal Windows validation suite:

```powershell
.\scripts\test_windows.ps1
```

Run the exact Release path with:

```powershell
.\scripts\test_windows.ps1 -Configuration Release
```

The hosted Windows CI separates its bounded full build from native test
execution. The validation build uses the same compiler configuration and
records provenance. The subsequent exact prepared mode verifies the source,
primary executable, complete registered CTest commands and native test
binary identities, executes every case without rebuilding, and checks the
inventory again before recording validated provenance. A missing or changed
prepared build is an error, not a skipped test. Local default commands above
continue to configure/build/test as before.


For a single executable-backed test, provide an exact regular-expression
filter:

```powershell
.\scripts\test_windows.ps1 -Configuration Debug -TestFilter '^henka_gizmo_tests$'
```

The validation script resolves a unique executable CTest entry to its matching
CMake target and builds only that target plus its direct build dependencies.
The complete `henka_tests` executable has two complementary CTest entries:
`henka_tests` runs every group except object authoring, and
`henka_sandbox3d_object_authoring_tests` runs that same complete dedicated
group. This avoids executing the expensive authoring assertions twice during
the full CTest run. To run the complete executable's registered groups with
one targeted build, select both entries:

```powershell
.\scripts\test_windows.ps1 -Configuration Debug -BuildTarget henka_tests -TestFilter '^(henka_tests|henka_sandbox3d_object_authoring_tests)$'
```

Running the built `henka_tests` executable directly with no arguments still
runs all groups in their original order in one process. The full CTest suite
also runs `henka_test_group_partition_tests`, which uses the executable's
group inventory to verify that the two partitions omit or duplicate no group.
CTest registrations carry a 300-second per-test timeout, and the normal
PowerShell validation path also passes that same finite ceiling explicitly.
Configure/build/test command invocations have an outer command timeout so one
deadlocked test or tool cannot consume the entire validation job. Exact
candidate validation likewise bounds each build, test, and package child stage
and terminates its process tree on timeout. The normal test path writes fresh
build provenance after its successful test pass, so hosted CI packages that
proven artifact directly instead of performing a redundant second Debug build.
Hosted Windows CI adds tighter step-level budgets around the normally short
build, package, graphical smoke, Release-test, and external-template stages so
failures are localized before the whole-job timeout. Release validation runs
in an independent Windows job with its own pinned software OpenGL fallback, so
it executes in parallel with the Debug/package path instead of adding its full
duration to that path's critical chain.
Ambiguous selections and script-backed tests keep the broader build fallback.
When the existing CMake cache still matches the repository and dependency
configuration, the explicit configure step is skipped; the normal build
system remains responsible for detecting source changes during the build.
Exact-candidate validation continues to use its own isolated build tree and
provenance.

The GitHub Windows workflow runs independent Debug/package, Release, sanitizer runtime, native modeling/soak, packaged runtime smoke/stress, and external consumer template jobs, followed by the exact-candidate delivery-ready attestation. Debug/package includes the clean product-startup and package lifecycle gates. The full Debug CTest inventory uses a measured 1,680-second suite watchdog, a 30-minute enclosing test step, and an unchanged 75-minute job limit; the per-test timeout is 300 seconds. Release has an independent measured 1,800-second suite watchdog, a 32-minute enclosing test step, and a 70-minute job budget covering build and delivery. Its 300-second per-test timeout and exact full-inventory verification are unchanged. Hosted llvmpipe soak uses a 90-second no-progress watchdog, 120-second per-iteration hard limit and 25-minute step limit. Local defaults remain 30 and 120 seconds. Failures terminate the captured process tree; progress and clean shutdown are required. These bounds are acceptance infrastructure, not a hardware performance target.

Full Windows CI runs on pull requests, pushes to `main`, and explicit dispatch. Ordinary work-branch pushes do not independently trigger a second run. Required checks must pass for the exact pull-request head before integration; the subsequent `main` run validates the merged result. Use focused local validation for narrowly scoped changes, preserve applicable exact-source evidence, and run the complete required integration/release gates before promotion. Do not treat a passed earlier candidate or an unexecuted test as a new acceptance result.

### Sanitized runtime gate

Run the first-party memory-safety gate with:

```powershell
.\scripts\test_sanitized_runtime_windows.ps1
```

The renderer-independent runtime and supported tests are built with `HENKA_ENABLE_SANITIZERS=ON`.

| Compiler | Sanitizer policy |
| --- | --- |
| MSVC | AddressSanitizer |
| Clang/GCC | AddressSanitizer + UndefinedBehaviorSanitizer |

Bundled third-party sources are not instrumented by this gate. Graphical, packaging, and external-project validation remain separate required checks.

## Optional native workbenches

The graphical build exposes experimental `henka_weather_workbench` and `henka_physics2d_workbench` targets excluded from the default build. Build either explicitly with `cmake --build <configured-build-directory> --target henka_weather_workbench --config Debug` (substitute the physics target as needed). The `henka_animation_workbench` target requires configuring with `-DHENKA_BUILD_ANIMATION_WORKBENCH=ON`. The read-only `henka_scene2d_preview` target similarly requires `-DHENKA_BUILD_SCENE2D_PREVIEW=ON`; invoke it with a trusted project root and a confined relative `.hscene` path. See [2D foundations](2d-foundation.md) for controls and acceptance boundaries. These examples are not included in the normal package. Their registered helper tests do not establish interactive workbench acceptance.

## Run the Sandbox

```powershell
.\scripts\run_sandbox3d.ps1
```

The development run script launches the built Sandbox from the executable directory under the path returned by `Get-HenkaBuildRoot`.

## Package the Sandbox

Create a run-ready Windows Sandbox package with:

```powershell
.\scripts\package_sandbox3d_windows.ps1
```

The package is written under the path returned by `Get-HenkaPackageRoot`, beneath
`_local/packages/<checkout-key>/HenkaSandbox3D/`.

### Package contents

The package includes:

- `HenkaSandbox3D.exe`;
- runtime assets under `assets/`;
- generated Giraffe and Rocket glTF scenes and sibling buffers under `assets/models/`;
- residency stress fixtures under `assets/textures/residency/`;
- `docs/help/sandbox3d.md`;
- `PACKAGE_INFO.txt`;
- `README.txt`;
- `user/` when local packaged settings already exist. On the first package
  refresh after this storage migration, settings from the old canonical
  checkout's `out/HenkaSandbox3D/user/` are copied once without modifying that
  legacy source. An explicit `-ResetUserData` records the reset in the package
  so a later refresh does not silently restore legacy settings.

Required runtime DLLs are copied beside the executable when needed.

### Terrain stream stress mode

The packaged executable accepts:

```text
--terrain-stream-stress
```

The mode seeds or reuses the bounded Terrain fixture, verifies the active camera's one-region CPU/physics/render demand window, crosses into generated regions, returns to the original region, and checks bounded collision overlap on return.

This is a runtime streaming foundation check. Broad-world streaming and automatic background regeneration remain open work.

### Preserve or reset packaged settings

Normal packaging refreshes executable, assets, and offline help while preserving
`user/` inside the resolved package root.

Clear packaged Sandbox settings explicitly with:

```powershell
.\scripts\package_sandbox3d_windows.ps1 -ResetUserData
```

## Visual evidence

After a Debug build, capture the same camera in Solid, Material Preview, and Rendered modes:

```powershell
.\scripts\capture_visual_evidence_windows.ps1
```

Evidence is written under the path returned by `Get-HenkaEvidenceRoot`:

```text
_local/evidence/<checkout-key>/
```

The capture path uses deterministic framing after the final Scene View aspect is known. Capture runs leave normal user camera settings unchanged.

Rendered mode exercises scene lighting, shadows, HDR/IBL presentation, bloom, and temporal presentation. Material Preview uses the deterministic preview-light policy.

### Capture a packaged executable

```powershell
. .\scripts\henka_script_common.ps1
$repoRoot = (Resolve-Path .).Path
$packageRoot = Get-HenkaPackageRoot -RepositoryRoot $repoRoot
$evidenceRoot = Get-HenkaEvidenceRoot -RepositoryRoot $repoRoot
.\scripts\capture_visual_evidence_windows.ps1 `
    -Configuration Release `
    -ExecutablePath (Join-Path $packageRoot "HenkaSandbox3D.exe") `
    -IncludeTerrain `
    -OutputDirectory (Join-Path $evidenceRoot "packaged-terrain")
```

`-IncludeTerrain` captures the three application-only Terrain images plus deterministic material-close and four-region corner views. The automated guard covers packaged launch, Rendered-path distinction, non-flat terrain framing, and bounded viewport composition.

Human visual QA remains required for appearance, readability, topology, material quality, and presentation judgment.

## Packaged validation

### Launch the package

Use either:

```powershell
.\scripts\run_packaged_sandbox3d_windows.ps1
```

or open the resolved package root in Explorer and launch `HenkaSandbox3D.exe`.

A first packaged run with no settings file opens the stable `Standard` workspace shell. The Windows Sandbox uses the GUI subsystem and does not create a separate console window. Normal interactive controls live in the in-window workspace. Automation can still capture diagnostic output through redirected standard streams.

### Bounded startup soak

```powershell
.\scripts\soak_packaged_sandbox3d_windows.ps1
```

The default run performs ten isolated startup iterations and requires the normal completion marker plus clean allocation shutdown on every iteration.

Hosted Windows CI may use `-AllowHeadlessUnavailable` for runners without an OpenGL-capable desktop video driver. Other process failures remain fatal. Local runs remain strict by default.

### Full packaged check

```powershell
.\scripts\check_packaged_sandbox3d_windows.ps1
```

The packaged check verifies:

- expected packaged files;
- generated glTF and editor-owned HAMS sources;
- startup help text and package marker;
- runtime-mode reporting when available;
- UI state logs when available;
- selected interaction checks;
- clean window-close shutdown;
- non-interactive Terrain streaming;
- texture residency;
- temporal presentation;
- material-instance override, refresh, reset, and invalid-edit stress;
- environment stress paths.

The non-interactive path runs from the package root and validates relative asset ownership without repository-root assumptions.

Human desktop QA should still review viewport containment, dock readability, control spacing, utility readability, and overall visual behavior.

## External project validation

### External graphical game template

Validate `templates/external_game_minimal` with:

```powershell
.\scripts\test_external_game_template_windows.ps1
```

The validation uses the stable scratch root at
`_local/bld/<compact-build-key>/tv/external_game_minimal/` and configures it against
the current Henka checkout.

Current public-API coverage includes:

- authoring mesh creation and stable topology identities;
- scene object creation and picking;
- linked physics;
- duplicate/delete behavior;
- Terrain material, editing, collision, render-data, persistence, and restart flow;
- a real graphical Rendered draw with HDR/shadow diagnostics;
- Lua and HenkaScript behavior assets through the public Scene Document runtime;
- shared input, interaction, physics, events, and typed state;
- a real external WAV asset loaded through the Henka asset manager;
- a real scene entity with persisted Audio emitter configuration;
- spatial source movement and listener movement through the production mixer;
- stale-entity Audio cleanup.

The external executable uses public Henka APIs and does not include Sandbox source.

See [External Game Projects](external-game-projects.md) for the consumer model and project layout.

## Manual CMake commands

A Developer PowerShell can use the shared toolchain and build-root resolver:

```powershell
. .\scripts\henka_script_common.ps1
$repoRoot = (Resolve-Path .).Path
$buildRoot = Get-HenkaBuildRoot -RepositoryRoot $repoRoot
$cmake = Get-HenkaCMakePath
$ctest = Get-HenkaCTestPath -CMakePath $cmake
& $cmake -S . -B $buildRoot
& $cmake --build $buildRoot --config Debug
& $ctest --test-dir $buildRoot --output-on-failure -C Debug
```

Build output remains under the canonical sibling `_local` root.

## Generated output and runtime assets

Sandbox runtime assets live under:

```text
assets/shaders/
assets/textures/
assets/models/
```

CMake copies `assets/` beside the Sandbox executable after build.

Builds, packages, test fixtures, captures, and caches under `_local/` are
generated locally and should not be committed. Package-local `user/` data is
also generated locally.

Running:

```powershell
.\scripts\clean_windows.ps1 -ConfirmNoActiveProcess
```

Before running the command, verify that no build, test, or Sandbox process is
using this checkout's build root. The switch is an explicit caller
confirmation; the script does not discover active processes itself.

The command removes the exact generated build root selected for the current checkout. It
preserves package output and package-local Sandbox settings; use the package
lifecycle controls only when package retention requirements permit cleanup.

The optional scene preview supports explicit `--edit` for experimental single-object edits, bounded undo/redo and save/reload. It remains read-only without that flag. See [2D foundations](2d-foundation.md) for controls and single-writer limits.

To build the experimental single-layer tilemap workbench, configure with `-DHENKA_BUILD_TILEMAP_WORKBENCH=ON` (client and examples enabled), then build target `henka_tilemap_workbench`. Invocation: `henka_tilemap_workbench <project-root> <layer.h2tm> <atlas> <tile-width> <tile-height> [--new | --frames N]`. The atlas must divide evenly into the tile dimensions. Arrows pan; wheel zooms; Q/E choose tile ID; R cycles square brush; left click paints; right click erases; middle click samples a tile; Ctrl+Z/Y undo/redo; F2 saves; F5 reloads when clean; Ctrl+F3 discards. New mode uses atomic create-only publication on a hard-link-capable filesystem; frame mode is read-only and bounded. It is opt-in, not default packaging or a production scene editor. See 2D foundations for limitations and acceptance gates.

The saved scene preview can also include one read-only H2TM layer: `henka_scene2d_preview <root> <scene.hscene> --tiles <layer.h2tm> <atlas> <tile-width> <tile-height>`. Combine with `--edit` to edit sprites only, or `--frames N` for bounded read-only execution. The layer uses unit cells and the supplied evenly divisible atlas; F5 reloads both assets only when clean. Tile content remains authored in the separate tile workbench. This preview is an opt-in tool, not an integrated standard-editor workflow.
The headless astronomical catalog importer is opt-in with `-DHENKA_BUILD_STAR_CATALOG_IMPORT=ON`, independent of the graphical client. Build target `henka_star_catalog_import`; invoke `henka_star_catalog_import <project-root> <source.csv> <destination.hstr> [--replace]`. CSV must use the exact header `id,ra_degrees,dec_degrees,magnitude` and J2000 coordinates. Default publication refuses existing destinations; explicit replacement is atomic. See [Advanced sky and weather](advanced-sky-weather.md) for data bounds, source provenance, and renderer integration limits.

Build the fixed epoch graphical star catalog preview with `-DHENKA_BUILD_STAR_CATALOG_PREVIEW=ON` (client and examples enabled). Run `henka_star_catalog_preview <root> <catalog.hstr> <TT-JD> <UT1-JD> <latitude> <east-longitude> [--frames N] [--capture BMP_PATH]`. Dates must be explicit astronomical time scales, not UTC; the supported range is that of the existing celestial frame. Arrow keys look around. `--capture` requires a bounded `--frames N` run and writes one BMP from Henka's next completed main-window framebuffer without desktop capture or foreground activation. This HDRI-only preview is not yet integrated with the procedural atmosphere. See [Advanced sky and weather](advanced-sky-weather.md) for supported limits and renderer integration.

### Optional 2D authoring and runtime tools

The same optional tile workbench build also provides the headless `henka_tileset2d_tool` for authoring H2TS metadata. Invoke `henka_tileset2d_tool <project-root> <metadata.h2ts> create <atlas-width> <atlas-height> <tile-width> <tile-height>` to create a new metadata asset, or use `inspect`, `collision <tile-id> <decimal-mask> <none|solid|trigger|one-way>`, `add-rule <terrain> <variant> <required-mask> <forbidden-mask> <priority> <weight>`, `remove-rule <1-based-rule-index>`, or `seed <uint64>`. Collision removal requires mask zero and mode none. Terrain mask bits are N, E, S, W, NE, SE, SW, NW. Rules use existing priority and weighted deterministic selection. Open the map workbench with the H2TS reference to inspect rendered variants, F1 collision metadata and collision-aware routes. Restart the workbench to reload modified tileset metadata.


With `-DHENKA_BUILD_SCENE2D_PREVIEW=ON`, build the optional `henka_scene2d_play` and `henka_player2d_tool` targets. The player tool accepts `henka_player2d_tool <root> <scene.hscene> inspect`, `remove <object-id>`, or `configure <object-id> <platformer|topdown> <half-x> <half-y> <speed> <acceleration> <gravity> <jump-speed> <terminal-speed> <collision-mask> <coyote-ticks> <buffer-ticks> <follow|fixed> [<graph.hag2> <initial-state>]`. Configure exactly one existing root-leaf sprite; collider half extents are world units. The optional graph must use the sprite's uniform atlas cell dimensions and a valid initial state. The tool changes only the canonical authored component. Then invoke `henka_scene2d_play <root> <scene.hscene> [--frames N]`. Play is independent of source authoring; F5 restarts from disk, and no gameplay pose is saved. Frame automation uses one deterministic rightward tick per submitted frame. This is an opt-in client, not default package or normal Sandbox Play.


The player authoring tool additionally accepts `camera <object-id> <dead-x> <dead-y> <lookahead> <response> [bounds <min-x> <min-y> <max-x> <max-y>] [pixel <ppu> <zoom>]` or `camera-default <object-id>`. For existing non-player root sprites use `parallax <object-id> <factor-x> <factor-y>`, `repeat <object-id> <x|y|both|none>` or `parallax-off <object-id>`. A repeating sprite must be axis-aligned. Create a root group with `group-add <name> <x> <y>`; `inspect` displays its assigned ID. Configure one ambient group using `ambient <object-id> <r> <g> <b> <min-layer> <max-layer>`, then point lights via `point <object-id> <r> <g> <b> <min-layer> <max-layer> <radius> <intensity> <shadow-mask>` and rectangle blockers via `blocker <object-id> <half-x> <half-y> <mask>`. Use `light-off <object-id>` to remove lighting metadata (remove point and blocker metadata before the ambient group). Colors are linear 0–1, radius and half extents are world units, masks are decimal uint32. Preview or Play the saved scene using the existing optional executables. This remains an opt-in tool, not a standard-editor workflow.


For an existing non-player root sprite, configure VFX with `henka_player2d_tool <root> <scene.hscene> particles <object-id> <seed> <delay> <interval> <burst> <lifetime> <duration> <vx-min> <vy-min> <vx-max> <vy-max> <ax> <ay> <scale-start> <scale-end> <alpha-end> <spin-min> <spin-max>`. Times are 60 Hz ticks; duration 0 is continuous, velocity/acceleration use world units per second/per second squared and spin uses radians per second. Use `particle-blend <object-id> <alpha|additive>`, `particle-event <object-id> <auto|tile|graph> [<layer-or-state-id>]` and `particles-off <object-id>`. Event bindings require finite emission duration. In the preview, F1 pauses/resumes and F4 resets the effect timeline; the preview does not require gameplay events. In Play, finite tile/graph effects wait for an actual matching event. This remains an opt-in tool, not a standard-editor workflow.


Configure an independent animated sprite with `henka_player2d_tool <root> <scene.hscene> animate <object-id> <graph.hag2> <initial-state> <flags>`; use `animation-off <object-id>` to remove the binding. The non-player, non-emitter sprite must use the same uniform atlas-cell contract as HAG2 player animation. Preview loads the graph from the project root and advances independent actors and VFX together; F1 pauses/resumes, F4 resets, F5 reloads. The authored flags are decimal uint32 values; a Play client may supply sparse runtime condition changes through `henka_play2d_step_with_animation_inputs`. This remains an opt-in tool, not a standard-editor workflow.
