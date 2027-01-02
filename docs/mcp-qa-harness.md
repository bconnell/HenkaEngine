# MCP QA Harness

> **Status:** Foundation plus face-authoring history, selected-object camera focus, tracked capture and scoped scene persistence

Henka Sandbox3D provides a bounded local MCP adapter for executable inspection
and semantic editor checks. The adapter exposes the existing Henka Action API
and Scene Document mapping; it does not create a second scene or identity
authority.

## Current scope

| Capability | Availability | Production authority |
| --- | --- | --- |
| Capability discovery | Available | MCP protocol adapter |
| Live scene observation | Available | Scene, viewport, and Action API state |
| Persistent-object selection | Available | Scene Document ID resolved by Game Authoring, then Action API selection |
| Selected-object camera focus | Verified in native Linux and Windows editor fixtures; current successor validation remains required | Existing editor Focus Camera action with persistent selection identity |
| Clean candidate exit | Available | Henka engine lifecycle |
| Face component editing (mode, selection, extrusion) | Available | Live authoring bridge and canonical mesh operation |
| Framebuffer capture | Actual Linux editor and Windows package workflow verified | Shared renderer queue and atomic create-new publication |
| Undo and redo through canonical authoring history | Available | Live authoring bridge and canonical history |
| Profile creation | Native asset controller and bounded visible draft, actual caller verification below | Scene Objects profile creation and existing editable part publication |
| Save and reload workflow | Actual Linux editor save, reload and dirty-confirmation verified; Windows package workflow passed | Canonical native Save and Reload scene transition |

The initial adapter is intentionally small. A tool is added only when the
same operation is available through a supported Henka product path. As applicable
production capabilities are completed, review and extend this surface through
the [active capability closure checklist](engine-completion-matrix.md#active-capability-closure-checklist).
Do not advertise operations until their canonical product path and actual
harness caller workflow are verified. For authoring, a canonical API alone
does not close the manual native editor parity gate. Demonstrate the same
operation through real visible editor tools, including the applicable
selection, editing, history and persistence steps, and compare its
authoritative result against the automated path. Diagnostic tools can
remain explicitly scoped to QA; they do not establish production authoring.

## Protocol boundary

The adapter uses newline-delimited JSON-RPC over local standard input/output
and reports MCP protocol revision `2026-07-28`. Each request is independent;
the adapter does not create a session or retain scene state between requests.
The `server/discover` response identifies the current candidate and advertised
tools. `tools/list` returns bounded input schemas. The adapter validates the
complete JSON-RPC envelope, scoped unique fields, and each tool's exact
argument schema before calling the product. Optional protocol metadata is validated as inert
JSON, never used to supply tool arguments. Integer IDs must be whole JSON
integers, and string request IDs are preserved as JSON string values. Semantic
names and property keys use their advertised literal spellings. Partial pipe
frames remain buffered without blocking the render thread; coalesced frames
are processed in order, and an oversized or NUL-containing frame is rejected
as a unit through its newline. Live scene observation measures and grows its
response from the actual state instead of silently dropping a frame when the
small compact-reply buffer cannot hold every object. An allocation or
serialization failure reports an explicit error rather than partial scene JSON.

```mermaid
flowchart LR
    Client[Local MCP client]
    Transport[Bounded JSON-RPC stdio]
    Adapter[Sandbox3D MCP adapter]
    Coordinator[Game Authoring coordinator]
    Action[Henka Action API]
    Scene[Live scene and Scene Document]
    Client --> Transport --> Adapter
    Adapter --> Coordinator
    Coordinator --> Action
    Action --> Scene
    Scene --> Adapter --> Transport --> Client
```

## Advertised tools

### `henka.observe`

Reads authoritative live state, including:

- render revision;
- framebuffer and scene-viewport dimensions;
- active shading mode and authoritative runtime camera position/orientation;
- persistent Scene Document IDs and live runtime entities;
- object names, visibility, and selection state;
- authoring geometry revision, selection mode, selected-component count, and
  topology counts when an object has an authoring mesh.

### `henka.select_object`

Accepts a persistent Scene Document ID. The Game Authoring coordinator resolves
that ID to the live entity, then the existing `HENKA_ACTION_COMMAND_SELECT_OBJECT`
path performs the selection. Missing or stale IDs return a structured semantic
error and do not silently select another object.

### `henka.focus_camera`

Accepts the positive persistent Scene Document ID of the currently selected
editable object; select it through `henka.select_object` first. Runs the
existing Focus Camera editor action and navigation-target update. The result
reports the resulting editor camera pose and persistent identity, with
`publication: next_frame`. The next `henka.observe` reads the published
scene camera after the normal frame update. Missing, stale,
unselected or Play-owned targets are rejected without changing selection or
camera authority. Scene-transition confirmation also blocks the action. The
operation does not edit mesh geometry, save a scene, or read an arbitrary path.

### `henka.capture_frame` and `henka.capture_status`

The trusted launcher must configure the existing
`HENKA_AUTOMATION_CAPTURE_OUTPUT_DIRECTORY` and
`HENKA_AUTOMATION_CAPTURE_REQUEST_FILE` paths together. The request accepts
only a nonempty label of at most 48 ASCII letters, digits, underscores or
hyphens; no path is accepted from the protocol caller. Both capture transports
share the existing per-launch capture sequence and single renderer queue.
A capture admission returns a pending ticket and generated filename, not a
completed frame. Query the latest tracked ticket through
`henka.capture_status`; the renderer reports pending, published or failed
with the captured dimensions and result. Stale tickets fail explicitly.
The new-only path uses the native atomic publication primitive and never
replaces an existing destination; a collision does not abort a successfully
rendered scene. Legacy file-request capture retains its established behavior.
A published receipt also reports the uppercase SHA-256 of the exact BMP bytes
written by the native serializer. Pending and failed receipts have no digest.
The packaged MCP check independently hashes the file and rejects a mismatch.
The digest is an integrity measurement, not a cryptographic signature or proof
of where scene assets originated. The receipt establishes completed framebuffer
file publication, not display presentation, and is not desktop screen capture. The launcher owns the output
directory and retention policy. The native renderer regression and protocol
suite exercise successful publication, collision rollback and rejected paths;
the actual native Linux MCP editor also published a valid 1280×720 frame, rejected an existing destination without changing it, then captured a subsequent frame and closed cleanly. The Windows package workflow passed this integration.

### `henka.save_scene` and `henka.reload_scene`

The observation includes `scene_token`, the exact byte-encoded identity of the
currently persisted relative scene path, or null for a scene without a save.
Both tools require that exact observed token. The supplied token is compared,
never used as a destination or source pathname. Save calls the existing native
scene document save operation and refuses Play, active modal/scene path dialogs,
or independently pending script, terrain or transform edits. It does not
perform Save As or claim those other edits were persisted. Reload requests the
existing scene transition; a clean scene reports `reloaded` after the canonical
operation succeeds. A dirty scene opens the existing confirmation and returns
`confirmation_required`. The adapter does not synthesize Save, Discard or
Cancel, or silently discard any edits. The native Linux editor fixture saved an edited 68-face object, reloaded it with the same persistent identity, and then reported confirmation_required for a subsequent unsaved 72-face edit without changing saved bytes. The Windows package workflow passed this integration.

### `henka.authoring_set_selection_mode`

Sets the live authoring component-selection mode for the currently selected
editable object. The supported values are `vertex`, `edge`, and `face`. The
returned `authoring_mode` value is `edit`, which describes the existing
authoring surface; the MCP adapter does not create a separate hidden edit-mode
authority.

### `henka.authoring_select_face`

Selects a face by its persistent object document ID and authoritative face ID.
The target must already be selected through `henka.select_object`, be editable,
and be in face-selection mode. Face IDs are discovered from the live
authoring mesh; callers must not guess them. Invalid, stale, or unavailable
faces return a semantic error.

### `henka.authoring_extrude_faces`

Extrudes the currently selected live faces through the same transactional
authoring operation used by the editor. The response reports the geometry
revision and topology counts before and after the operation. It does not
implement a second mesh mutation path.

### `henka.authoring_sculpt_dab`

Applies one native local-space sculpt dab to the selected editable object in vertex
mode. Supply the observed persistent `document_id` and expected `geometry_revision`
along with `mode` (one of the twelve advertised native brush names), finite
`center_x`, `center_y`, `center_z`, positive `radius`, `strength`,
`direction_x`, `direction_y`, `direction_z`, boolean `preserve_features`,
and `symmetry_axes` (0 disables; bits 1, 2, 4 enable local-origin X, Y, Z).
The native brush-specific validation still applies. The command refuses stale
revision, wrong owner/selection, Play, or competing preview/interaction state.
A successful nonempty dab commits one existing authoring-history operation;
a no-op reports zero changed vertices and does not create history. The response
includes changed vertices, applied dabs, old/new geometry revision and whether
a preview remains. The ordinary history tools undo and redo the committed
geometry. The command does not modify any persistent settings or accept
filesystem paths. Exact native and required Windows candidate validation
remain part of acceptance.

### `henka.authoring_undo` and `henka.authoring_redo`

Move the selected live editable object through its existing canonical
authoring history. Each response reports the operation, geometry revision,
topology counts before and after, and current selection state. The adapter
does not retain a second history or reconstruct mesh state itself.

### `henka.exit`

Requests clean shutdown of the local Sandbox3D candidate. It does not terminate
arbitrary processes or provide shell, filesystem, or operating-system control.

## Candidate identity

Launchers may provide `HENKA_CANDIDATE_ID`. The adapter reports that bounded
value in structured results so a harness can associate observations with the
executable it started. Candidate identity is provenance metadata, not a product
object ID and not an authorization mechanism.

## Validation

The protocol core has unit coverage for bounded parsing, discovery, tool
schemas, structured semantic errors, oversized requests, and callback routing.
The Windows production smoke starts the real packaged Sandbox3D executable and
proves this chain:

```text
live Sandbox3D scene
  -> server/discover and tools/list
  -> observe a real scene object
  -> resolve its persistent Scene Document ID
  -> select it through the canonical Action API
  -> observe the resulting live selection
  -> enter the existing face authoring selection mode
  -> discover and select the first authoritative face
  -> extrude it through the canonical authoring operation
  -> verify revision and topology advancement in a fresh observation
  -> undo through canonical authoring history and verify restored topology
  -> redo through canonical authoring history and verify restored topology
  -> reject an invalid face identity
  -> reject an invalid persistent ID
  -> focus the selected object through the editor action and verify the live camera pose (standard editor smoke)
  -> reject an invalid focus identity without changing the camera
  -> reject an invalid capture label, request a tracked frame and verify
     the receipt, BMP dimensions and completed file (standard editor smoke)
  -> reject a stale scene token, save and reload edited topology with
     the same persistent identity (native market fixture only)
  -> request clean exit
```

The smoke validates that protocol output remains on stdout while product
diagnostics remain on stderr. It uses a shared hard deadline for the launch,
responses (including capture-status polling), and shutdown. The standard
fixture verifies a tracked BMP and reports its SHA-256; only the native
market fixture writes and reloads a persisted scene. The expanded Windows
capture and persistence checks remain pending on the exact successor; the
native Linux fixtures also verify capture collision recovery and dirty-reload
confirmation.

The native spotlight upper-cutoff profile is currently authored through the scene and Scene Document APIs. Existing scene save/reload retains its canonical data through the Game Authoring save/load boundary, but no profile-specific light editing tool or independent MCP profile acceptance is claimed.

## Visual evidence boundary

The MCP adapter exposes launcher-authorized tracked capture through its
request and receipt tools. The repository's existing packaged Windows
visual-evidence workflow also remains available: it requests a completed
application-owned framebuffer using the separate file-request transport and
records its dimensions, SHA-256 and capture source. Both transports share the
native renderer queue; neither is desktop capture. The established visual
workflow is implemented by
[`capture_visual_evidence_windows.ps1`](../scripts/capture_visual_evidence_windows.ps1).
A successful process exit, published receipt or image file alone does not
establish visual acceptance; the current capture must be reviewed for the
intended visual claim. Canonical scene Save and Reload are available through
the bounded MCP tools and retain the normal product persistence and dirty-scene
confirmation rules.

## Security and ownership boundaries

- The adapter is local-first and has no network listener.
- Requests remain bounded at 8 KiB. Compact replies use a fixed small buffer;
  complete live observations use checked, measured allocations. Allocation and
  serialization failures return an explicit error, not truncated state. The
  adapter does not promise unbounded transport or memory availability.
- Product state, entity handles, persistent IDs, and mutations remain owned by
  Henka systems.
- MCP clients cannot invoke arbitrary shell commands, read arbitrary files, or
  bypass Action API validation.
- An MCP request cannot establish a capability that is absent from the normal
  editor, runtime, or public API path.

The MCP adapter is an interoperability and validation surface. It is not a
replacement for the editor, the Action API, the Scene Document, or the
renderer.

### Explicit triangle simplification

`henka.authoring_simplify` accepts the selected persistent `document_id`, the exact `geometry_revision` observed on that object, `target_triangles`, finite nonnegative `max_position_displacement` and `max_uv_displacement`, `minimum_normal_dot` in `(0,1]`, and explicit boolean `triangulate_first`. The native strict Simplify recipe rejects if protected features or the caller's error budgets prevent its target. The canonical authoring preview/commit/history boundary owns the edit. The response reports source/result face count, target and prior/resulting revisions. A stale revision, incompatible geometry, active preview or competing editor mode rejects without publishing a source change. It never assigns a runtime LOD automatically or writes a file; an explicit subsequent save uses the existing scene authority.


### `henka.authoring_create_profile`

Create one editable radial profile through the same native asset controller as Scene Objects. Use the current saved `scene_token`, exact observed `render_revision` and `profile_asset_name` (sent as `asset_name`), an ordered array of `[radius,height]` pairs, `segments`, `closed`, `smooth_sides`, `validation_pair_budget` and `working_byte_budget`. Length is bounded by the existing request transport and explicitly measured geometry and work admission, rather than an additional point quota. Radius is positive and height finite; the section must be simple. The current token, revision, name and editor ownership are checked before creating; the tool does not use a supplied path or save automatically. The response returns the actual newly selected document identity, resulting revision and topology counts. A nonpositive radius or insufficient working budget is rejected without publishing a part. The working-byte budget admits the estimated source/clone storage and face payload, and known impossible resource requests are rejected; it is not an allocator or renderer memory guarantee. This produces an editable HAMS asset, not a retained parametric recipe, automatic cross-section reconstruction or a complete LOD workflow. Saving uses the canonical scene action. Reload is intentionally rejected while a live asset document is active; a separate cold editor launch restores the saved profile identity and topology. The Linux software-rendered editor verified creation, rejected budgets, tracked capture, save and cold reopen, and separate visible editor input. Windows package validation is still required.

Controller animation appears in henka.observe as native_play_clip.gait. The state follows the committed source during a fade. fixed_tick advances once per simulation tick. Add phase_fraction_ms and incoming_fraction_ms to their respective integer phases. local_yaw_radians is measured relative to the actor. Pause holds the clock. A manual clip override removes gait until a fresh Play. Stop removes the runtime clip.
