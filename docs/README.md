# Documentation guide

Find the documentation for the task you want to perform. This guide is a
navigation map, not a new capability contract. Check the linked status and
limitations before relying on a workflow in a project.

## Start here

| I want to… | Read |
| --- | --- |
| Build Henka and launch the editor | [Build and validation instructions](building.md), [Sandbox help](help/sandbox3d.md) |
| Learn the editor controls | [Editor controls](editor-controls.md), [workspace and UI](ui.md) |
| Find out which features work today | [Current capabilities](current-capabilities.md), [status registry](capability-statuses.tsv) |
| Start a separate game project | [External game projects](external-game-projects.md), [runtime foundations](runtime-foundations.md) |
| Contribute a fix or feature | [Contributor guide](../CONTRIBUTING.md), [coding standard](coding-standard.md), [architecture](architecture.md) |
| Find the remaining work and acceptance criteria | [Engine completion matrix](engine-completion-matrix.md), [roadmap](roadmap.md), [dimensional expansion](roadmap-next-phases.md) |
| Report a security issue or get help | [Security policy](../SECURITY.md), [support](../SUPPORT.md) |

## Author a game or asset

| Task | Documentation |
| --- | --- |
| Native mesh creation, editing, topology, UVs, and sculpting | [Authoring mesh](authoring-mesh.md), [component identities](authoring-component-identities.md), [mesh combine validation](mesh-combine-validation.md) |
| Build with editable modular objects | [Modular native authoring](modular-authoring.md), [wall and opening modules](architecture-wall-authoring.md), [curbside modules](curbside-authoring.md) |
| Import models, textures, or materials | [Model loading](model-loading.md), [showcase asset provenance](showcase-assets.md) |
| Create characters | [Character authoring](character-authoring.md), [character creation scope](adult-only-character-creation.md) |
| Author a scene or manage Play | [Scene authoring architecture](scene-authoring-architecture.md), [editor controls](editor-controls.md) |
| Build a landscape and light it | [Terrain](terrain.md), [advanced sky and weather](advanced-sky-weather.md), [rendering realism](realism.md) |
| Configure movement or physics | [Physics](physics.md), [runtime foundations](runtime-foundations.md) |
| Create audio | [Audio](audio.md) |
| Author 2D or 2.5D projects | [2D foundations](2d-foundation.md), [2D animation assets](animation2d-asset.md), [dimensional roadmap](roadmap-next-phases.md) |

## Gameplay, behavior and persistence

| Task | Documentation |
| --- | --- |
| Use HenkaScript or Lua | [Scripting foundations](scripting-foundation.md), [action API](action-api.md) |
| Author dialogue | [Dialogue asset format](dialogue-asset-format.md), [dialogue runtime](dialogue-runtime.md), [dialogue project Play](dialogue-project-play.md), [dialogue script bridge](dialogue-script-bridge.md) |
| Connect scenes or persist player progress | [Scene routes](project-scene-routes.md), [player progress](project-player-progress.md), [project-scoped progress](project-scoped-progress.md) |
| Understand script-state persistence | [Restart checkpoints](script-state-restart-checkpoint.md), [multi-scene script state](script-state-multi-scene-progress.md) |
| Save, load, and recover authored data | [Persistence](persistence.md), [Scene Document ownership](scene-authoring-architecture.md#scene-document-ownership) |
| Run a dedicated server | [Dedicated server](dedicated-server.md), [runtime foundations](runtime-foundations.md) |

## Contributor orientation

Use the [architecture overview](architecture.md) to locate subsystem ownership.
The [scene authoring architecture](scene-authoring-architecture.md) describes the
authored Scene Document, independent runtime materialization, and
[Play lifecycle](scene-authoring-architecture.md#play-session-lifecycle). The
[model loading contract](model-loading.md#shared-import-model) describes candidate
validation and replacement of owned imported assets.

This diagram describes the build dependency direction, not a claim of
complete platform or subsystem support.

```mermaid
flowchart TD
    Sandbox["Sandbox editor"] --> Client["henka (graphical client library)"]
    Game["External graphical game"] --> Client
    Client --> Runtime["henka_runtime (shared runtime library)"]
    Server["Dedicated server"] --> Runtime
    Client --> SDL["SDL / OpenGL client dependencies"]
```

See [top-level boundaries](architecture.md#top-level-boundaries) for the actual
library contracts and [platform support](platform-support.md) for validation
scope. The runtime does not link the graphical client dependencies.

| Contributor task | Documentation |
| --- | --- |
| Find source ownership and editor modules | [Architecture](architecture.md), [editor module map](../CONTRIBUTING.md#finding-the-right-editor-module) |
| Validate a change | [Building and tests](building.md#tests), [completion checklist](engine-completion-matrix.md#active-capability-closure-checklist), [Sandbox QA checklist](qa/sandbox3d-manual-checklist.md) |
| Exercise programmatic editor actions | [MCP QA harness](mcp-qa-harness.md), [action API](action-api.md) |
| Verify packages and support boundaries | [Package provenance](package-provenance.md), [platform support](platform-support.md), [repository integrity](repository-integrity.md) |
| Check accessibility, distribution, legal and documentation obligations | [Compliance and accessibility](compliance-and-accessibility.md), [documentation standard](documentation-style.md), [license](../LICENSE), [branding](branding.md), [code of conduct](../CODE_OF_CONDUCT.md) |

## Design records

The [design directory](design/) holds dated design and implementation records.
Use them for rationale and historical context; the current capability inventory
and subsystem contracts govern present behavior.

## Maintain this guide

When adding or moving a live document, update the relevant task entry here.
Do not duplicate capability status, supported platform lists, commands, or
format contracts in this guide; link to their existing authority instead.
