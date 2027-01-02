# Sandbox 3D Help

`henka_sandbox3d` is Henka Engine's current visible example, editor workspace, and QA surface.

> **Default startup:** The Sandbox opens the `Standard` workspace with no selected scene object. The normal scene contains one editable product-native ground plane, the default sky/environment, and the editor grid. The Giraffe and Rocket are explicit reference assets loaded by capture and regression workflows.

## Contents

- [Default scene](#default-scene)
- [Quick controls](#quick-controls)
- [Compass and camera](#compass-and-camera)
- [Scene legend](#scene-legend)
- [Primitive gallery](#primitive-gallery)
- [Authoring workflow](#authoring-workflow)
- [Viewport tools and transforms](#viewport-tools-and-transforms)
- [Sandbox panels](#sandbox-panels)
- [Game authoring and Play](#game-authoring-and-play)
- [New Scene](#new-scene)
- [Open Scene](#open-scene)
- [Move Scene](#move-scene)
- [Duplicate Scene](#duplicate-scene)
- [Delete Scene](#delete-scene)
- [Unsaved scene changes](#unsaved-scene-changes)
- [Scripting source panel](#scripting-source-panel)
- [Physics QA](#physics-qa)
- [Terrain tools](#terrain-tools)
- [Workspace docking and detached windows](#workspace-docking-and-detached-windows)
- [Diagnostics](#diagnostics)
- [Viewport shading](#viewport-shading)
- [Stress and validation modes](#stress-and-validation-modes)
- [Packaged runs](#packaged-runs)
- [Current limitations](#current-limitations)

## Default scene

The normal product-native scene contains:

- **Ground** — editable restrained graphite/slate surface with subtle albedo, normal, and wet/dry roughness variation;
- **Default environment** — the normal sky/environment lighting path;
- **Debug Grid** — floor grid for scale, depth, and movement reference.

The Giraffe and Rocket glTF files are deterministic repository-owned fixture assets generated during the Windows build and packaged beside their binary buffers. They are not instantiated by ordinary startup.

Normal startup follows this content path:

1. create the ordinary ground through the supported native authoring path;
2. create the normal scene camera and default sky/environment;
3. restore valid saved local Sandbox/editor state.

Use the explicit showcase capture and regression workflows when the imported Giraffe or Rocket reference assets are required.

Terrain is dormant in the starter scene. Open `Utility > Terrain` and choose
`Create Terrain` to request the normal streaming, rendering, collision, and
editing path. This explicit product action creates terrain content; startup
does not seed terrain regions automatically.

The HAMS files are persisted native-editing derivatives of fixture geometry. Their provenance does not establish independent user-authored geometry.

The default showcase materials use their own material factors. The primitive-gallery cube texture belongs to the engineering sample path.

### Local settings

The Sandbox stores local settings for:

- wireframe/shading state;
- grid visibility;
- mouse sensitivity;
- camera preset;
- camera pose where currently supported;
- orthographic zoom;
- panel visibility;
- workspace state;
- supported Compass settings;
- saved layout and panel presentation state.

`Focus Viewport` is a temporary layout and is not the startup state.

## Quick controls

| Input | Action |
| --- | --- |
| `W A S D` | Move across the scene |
| `Q / E` | Move down / up |
| `Shift` | Move faster |
| Mouse | Look while mouse capture is active |
| `Right Mouse` / `Tab` | Toggle mouse capture |
| `Left Mouse` | Use the active viewport tool while capture is released |
| `Alt + Left Mouse` | Orbit around the selected object or current view target |
| `Middle Mouse` | Pan |
| Mouse Wheel / touchpad scroll | Default zoom (Perspective dolly or orthographic height); Ctrl+scroll always zooms |
| Two-finger scroll | Orbit or Pan tools move the viewport using both axes, without a held mouse button |
| Alt+scroll / Shift+scroll | Orbit / pan in Scene View |
| Compass click | Snap to Front, Back, Left, Right, Top, or Bottom |
| Compass drag | Orbit around the navigation target |
| Compass `P/O` | Toggle Perspective / Orthographic projection |
| `F1` | Toggle legacy wireframe state |
| `F2` | Print scene legend to console |
| `F3` | Show/hide debug grid |
| `F4` | Show/hide Sandbox panels |
| `F5` | Switch Standard / Focus Viewport layouts |
| `F` | Frame selected object |
| `H` | Print controls and scene legend |
| `Home` | Reset camera view |
| `Escape` | Cancel an active operation or dialog; otherwise close the UI, release mouse capture, then request exit. Dirty Scene Document, Terrain, or project startup-scene settings open Save / Discard / Cancel |
| Window close | Close immediately when clean; dirty Scene Document, Terrain, or project startup-scene settings open Save / Discard / Cancel |

### Transform hotkeys

With a visible unlocked selection:

| Input | Action |
| --- | --- |
| `M` / `G` | Start Move |
| `R` | Start Rotate |
| `S` | Start Scale |
| `X`, `Y`, `Z` | Choose transform axis |
| `Enter` / `Left Mouse` | Confirm |
| `Escape` / `Right Mouse` | Cancel and restore original transform |
| Either `Ctrl` | Stepped adjustment |
| Either `Shift` | Finer movement |

Changing selection, clearing selection, hiding or locking the target, or changing tools cancels the active transform session.

Custom profiles are documented in [editor-controls.md](../editor-controls.md).

### Material texture assignment

For a selected object with an editable manager-backed material instance, expand
`Object Details > Materials` and choose `Choose` beside Base Color, Normal,
Metal/Rough, Occlusion, Emissive, Thickness, or Transmission. Henka opens
`Utility > Assets` in texture mode for that exact object and slot. Selecting a
manager-known texture only selects a candidate; `Apply` performs the
transactional slot update. `Cancel` closes the picker without changing the
material. `Clear` and `Inherit` remain explicit Object Details actions.

If the target selection changes while the picker is open, Henka cancels the
pending assignment instead of applying the texture to a stale or different
object.

### Asset fallback recovery

`Utility > Assets` marks manager-known source failures as unavailable fallback
entries. Failed file-backed texture and OBJ/glTF mesh entries expose `Retry`
only when their metadata marks the source as reloadable. Embedded glTF images
that fell back after decode failure have no separately addressable source and
do not expose `Retry`. Retry uses the existing asset-manager recovery API for
the exact cached source identity. A failed retry keeps the fallback object and
metadata intact; a successful retry replaces the cached payload in place so
existing borrowers observe the recovered asset without pointer churn.

## Compass and camera

The Scene View contains a compact procedural Compass overlay in the upper-right by default. The globe is smaller than its original presentation to leave more of the scene visible on laptops. Its six labeled axis targets retain their normal 26-unit hit rectangles; the globe responds to narrow and high-DPI logical viewports and the existing Small, Normal, and Large settings remain selectable.

The Compass uses the active camera basis and provides:

- `N/E/S/W` orientation;
- Top and Bottom targets;
- canonical view snaps;
- drag orbit around the current navigation target;
- `Persp` / `Ortho` projection toggle;
- an info strip for orientation, position, and target modes.

Utility > Settings controls:

- visibility;
- left/right placement;
- size;
- info-strip visibility;
- info mode;
- smooth snap navigation.

Compass preferences share one editor settings model and save transactionally to the local settings file.

A missing navigation target disables target-dependent snap/projection actions and reports the missing target directly.

### Camera presets

`Camera/Status` exposes:

- Perspective 3D;
- Side 2.5D;
- Top-down 2.5D;
- Isometric 2.5D.

Use Orbit, Pan, Mouse Wheel or touchpad scrolling, `F`, and `Home` to test framing, projection-aware zoom, navigation, and preset reset.

Whole-object Focus Camera and Frame Selected use the selected logical object's
bounds and center, retaining that center as the orbit target. Framing fits the
visible Scene View aperture below modeling controls and outside the active
compass overlay, preserving the current projection. If the viewport is too
small to center the whole object without obstruction, expand Scene View or
collapse modeling options. Explicitly selected face framing remains its
component-specific operation.

Normal startup and `Home` share the scene-first framing path. The ordinary ground plane is the fallback framing subject when no authored object is selected. Old transient camera-pose settings are not automatically restored.

## Scene legend

| Object | Purpose |
| --- | --- |
| `Ground` | Editable slate/graphite receiver and ordinary starting surface |
| `Default environment` | Product-native sky/environment lighting |
| `Debug Grid` | Floor reference for position, depth, and movement |

The `Showcase Giraffe` and `Showcase Rocket` entries appear only in explicit reference and regression workflows.

## Primitive gallery

Run:

```text
henka_sandbox3d.exe --primitive-gallery
```

This opens the engineering sample content, including:

- `Textured Cube`;
- `Material Ball`;
- `glTF Marker`;
- `Missing Texture`;
- `Missing Model`;
- foliage;
- realism material row;
- engineering primitives.

The fallback-texture and fallback-model examples prove visible failure behavior without stopping the engine.

### Native gameplay audio point

Use **Scene Objects > Gameplay > Audio Emitter** in the scene (not an open mesh
asset) to create a selected spatial Audio authoring point. It is a real
Scene Document object with a transform, no renderer source and no collider.
The editor draws source-less non-rendering points as diamonds in Scene View;
select their hierarchy rows to move them normally. Those markers are editor
overlays, never Play geometry.

The point intentionally starts disabled with an empty clip. In the existing
Object Details **Audio** controls, enter a confined project-relative Clip Path,
then Enable. Gain, pitch, bus, distances, looping and streaming use the ordinary
Audio authoring path. Save Scene preserves the authored properties; Play creates
the configured runtime emitter on its cloned entity and Stop retires its voice.
Creating an emitter is unavailable during Play. No fixture sound is silently
inserted into the project.

## Authoring workflow

### Textured Cube

In `--primitive-gallery`, select `Textured Cube` and open Object Details > Authoring.

The current authoring workflow provides:

- Vertex mode;
- Edge mode;
- Face mode;
- Extrude;
- Inset;
- Bevel;
- Subdivide;
- Project UV;
- Pack UV;
- Undo;
- Redo;
- Save Source;
- Reload Source.

Viewport picking resolves directly against authored polygons and component identities.

### Selection presentation

| Mode | Visual presentation |
| --- | --- |
| Vertex | Amber cross markers |
| Edge | Cyan segments with endpoint markers |
| Face | Orange outline with center marker |

The most recently picked component is the active edit target and receives a stronger mode-specific highlight.

The viewport also shows:

- active topology mode;
- selected-component count;
- cached projected topology outline for editable subjects.

Newly created or imported authoring wrappers begin with no component selection. The whole-object outline remains visible until a component is selected.

### Selection operations

Current bounded selection operations include:

- click select;
- `Ctrl`-click add;
- box replace;
- `Ctrl`-drag add;
- `Shift`-drag subtract;
- Grow Selection;
- Select Connected;
- Select All;
- Select None;
- Invert;
- Shrink.

Normal selection accepts visible front-facing authored components. X-Ray permits front-facing source selection through occluding mesh surfaces while preserving material and asset data.

Small and medium meshes use projected coverage/depth subdivision. Dense imported meshes use a fixed screen-space spatial index. Index overflow uses conservative topology presentation to keep selection feedback bounded.

Frontmost same-showcase spot/decal primitives route back through the selected source mesh so visible layered content remains pickable through the authoring representation.

### Component transforms

Current bounded component transforms include:

- Move X+;
- Move Y+;
- Move Z+;
- Rotate Selected;
- Scale Selected;
- Soft Move X+;
- Soft Move Y+;
- Soft Move Z+;
- face-normal translation;
- selected extrusion workflows supported by the active component domain.

Sandbox Rotate and Scale use the median pivot. The authoring API also exposes active-component and per-face individual pivots plus world, local, and face-normal rotation orientation.

At compact Scene View widths, component mode, Select, Move, Rotate, and Scale
remain directly visible. Orientation, pivot, Snap, and X-Ray are available in
the labeled `Options` disclosure. Its collapsed status line continues to show
the active orientation, pivot, Snap, and X-Ray states. Wider Scene Views keep
those controls inline. The disclosure changes presentation only; it does not
change authoring state or keyboard bindings.

Soft Move uses a one-ring linear falloff:

- selected vertices receive full movement;
- directly adjacent vertices receive half movement.

All successful operations publish through the shared topology, evaluated mesh, bounds, linked physics, and undo path.

### Imported showcase editing

For Showcase Giraffe or Showcase Rocket:

1. Open Object Details > Authoring.
2. Choose `Make Editable`.
3. Select a visible Vertex, Edge, or Face component.
4. Use Grow Selection or Select Connected as needed.
5. Apply supported Move, Scale, Soft Move, Bevel, or Extrude operations.
6. Use Undo/Redo to verify authoring history.
7. Use Save Project / Reload Project to verify persisted authoring state.

The visible workflow uses generic Henka authoring tools. Showcase-specific geometry shortcuts are not part of the production authoring path.

### Own Material

`Own Material` promotes the selected manager-owned definition into the bounded editable material-instance path.

Current compact controls include:

- base color;
- metallic;
- roughness;
- emissive strength;
- IOR;
- transmission;
- subsurface amount;
- subsurface thickness;
- subsurface tint;
- bounded procedural detail-normal texture creation;
- bounded metallic-roughness texture creation;
- Undo Mat;
- Redo Mat.

Save Project can persist the supported owned-material sidecar with PBR scalars, colors, flags, alpha mode, and material texture identities.

### Native authored assets

The visible native-authoring workflow supports:

1. enter an asset name;
2. choose `New Asset`;
3. add bounded primitive parts.

Available primitive parts include:

- Box;
- Cylinder;
- Cone;
- UV Sphere;
- all-quad Quad Sphere.

UV Sphere retains latitude/longitude topology with triangular pole caps. Quad Sphere uses closed shared-vertex cubed-sphere topology with four-sided faces.

The resulting document uses native authoring storage, carries `HENKA_PRODUCT_NATIVE_AUTHORED` provenance, and supports bounded save/close/reopen.

### Repository-owned showcase source refresh

`scripts/capture_editor_owned_authoring_sources_windows.ps1` refreshes repository-owned showcase authoring sources through the visible workflow.

The script:

- uses an isolated executable copy;
- does not generate or directly assemble showcase geometry;
- records SHA-256 hashes for resulting `.hams` files.

### Authoring persistence and history

Save Source and Reload Source use a confined Sandbox user-data slot.

Candidate success is required before evaluated mesh and scene bounds are replaced.

Save Project writes the bounded native source and optional owned-material sidecar. A valid saved showcase state restores transactionally on a later normal Sandbox launch. Malformed or missing saved state preserves the imported render.

Face selection participates in authoring history:

- topology edits select their result;
- Undo/Redo restores matching face identity when valid;
- editing after Undo clears the redo branch.

The Authoring section reports evaluated render-mesh material-region range after successful edit, undo, redo, save, and reload. Region values currently provide metadata continuity diagnostics. Multiple renderer material-instance selection by region remains future work.

General arbitrary mesh-file open/save remains unfinished.

### Sculpt morph presets

Select an editable mesh in Vertex selection mode and expand **Sculpt Brush**.
After a sculpt preview and after releasing the brush, enter a **Morph name**
and choose **Save New Morph**. The editor writes a new `.hmrp` in its
user-data directory; an existing name is never overwritten. Saving does not
commit the preview or create an Undo step.

To reuse the preset, finish or cancel any active preview, select a mesh with
matching committed rest positions, stable identities and ordered topology, and
enter the same name without the extension. Choose **Preview Saved Morph**.
The editor retains the current materials and UVs. Choose **Apply Brush** to
commit through authoring history, or **Cancel Brush** to restore the original.
An incompatible mesh or malformed file is rejected without changing the source.
This is a mesh-shape preset, not a complete character or wardrobe export.

### Loose components

The authoring representation supports:

- polygonal surfaces;
- loose source vertices;
- standalone wire edges.

The Sandbox renders loose vertices and standalone edges as viewport point/line primitives and exposes bounded create/edit controls.

Generalized loose-component editing and broad topology coverage remain future work.

## Viewport tools and transforms

The Viewport Tool section exposes:

- Select;
- Orbit;
- Pan;
- Move;
- Rotate;
- Scale.

### Tool behavior

**Select** keeps normal object picking active.

**Orbit** uses left drag around the current view target.

**Pan** uses left drag to move the current view target.

**Move** drags the selected object along a world axis.

**Rotate** rotates the selected object around a world axis.

**Scale** keeps the center square for uniform scale. Its X, Y, and Z axis
handles change only the matching local scale component and follow the selected
object's orientation.

The Tools panel also provides snapping state and current move, rotate, and scale snap values.

### Touchpad-friendly Select behavior

In Select mode, dragging empty Scene View space beyond the small drag threshold pans the camera. Ordinary clicks continue to perform selection.

### Gizmo rules

The transform gizmo:

- uses viewport-relative framebuffer coordinates;
- keeps the center scale handle for uniform scaling and provides local-axis X,
  Y, and Z handles for per-component scale;
- uses the same projected handle model for drawing and hit testing;
- stays clipped to Scene View;
- stops safely if the selected object becomes hidden or invalid;
- stops safely when viewport state changes during drag;
- uses internal helper pieces excluded from normal runtime selection and Scene Objects.

In Vertex, Edge or Face mode, Move, Rotate and Scale target the selected mesh components, not the whole object. G/R/S use the same edit session. X/Y/Z constrain an axis, numeric rotation uses degrees, and numeric scale uses a multiplier. Confirm to commit one undoable edit; Escape or lost capture cancels. Normal selection respects unrelated opaque geometry; X-Ray permits selecting through it while retaining the front-facing rule.

Hidden objects are automatically transform-locked. Showing an object does not unlock it. `Unlock Transform` is explicit.

Direct Transform QA controls exercise selected-object mutation through the same Action API and provide a diagnostic path when gizmo interaction needs investigation.

## Sandbox panels

Press `F4` to show or hide panels. Press `F5` to switch the primary workspace mode.

### Workspace modes

- **Standard** — stable editor shell with dedicated Scene View.
- **Focus Viewport** — temporary scene-dominant layout.
- **Saved/custom layouts** — user-controlled panel topology and placement.

When panels are hidden, a small viewport hint shows the `F4` and `F5` controls.

### Editor UI Scale

Open `Utility > Settings` and choose **Editor UI Scale**: `100%`, `125%`,
`150%`, or `200%`. The selected scale is a persisted global editor
preference; switching or restoring a workspace layout does not change it.
Operating-system display scaling is separate from this preference.

If expected panels are missing after a build, refresh the package:

```powershell
.\scripts\package_sandbox3d_windows.ps1
```

Then verify that `PACKAGE_INFO.txt` under the package root returned by
`Get-HenkaPackageRoot` was refreshed.

### Tools panel

The Tools panel currently provides:

- Build, Game, and World work-context controls;
- saved/custom layouts;
- `Main` page;
- `Panels/Status` page;
- Grid toggle;
- Wire toggle;
- Frame Selected;
- Reset View;
- Zoom In / Zoom Out;
- Camera/Status;
- Perspective / Side / Top-down / Isometric camera presets;
- Select / Orbit / Pan / Move / Rotate / Scale viewport tools;
- snap controls;
- Hit Boxes toggle;
- Save Settings;
- Reset Layout;
- panel visibility toggles;
- Help;
- Scene Legend;
- Paths;
- Settings;
- Diagnostics;
- Transform QA;
- Object Info;
- Physics QA;
- Open Native Panel Test;
- current action/warning status.

Help, Terrain, Settings, Diagnostics, Transform QA, and Physics QA scroll independently when their content exceeds the Utility panel viewport. Use the mouse wheel over the content or drag the scrollbar. The navigation stays visible and controls outside the viewport cannot receive clicks. Settings retains its existing saved scroll position; the other destinations retain their positions for the running editor session.

### Scene Objects panel

Scene Objects lists current scene objects by name. The twelve existing primitive
creation tiles are grouped into Geometry (cube, cylinder, cone, both spheres,
grid), Forms (tube, torus, capsule, vessel) and World (tree, grass). Choose
a category above the icon tiles. Empty categories stay hidden, and each
visible tile uses the existing native creation action with its readable label
and full tooltip. The responsive palette uses consistent hit rectangles and
keeps the category selector pinned when the available dock permits a complete
tile; at small sizes it is the first scrollable row. Scroll the action region
for controls below the fold. Revolve Profile, Clone, Delete and
native asset actions remain in the same action region, separate from hierarchy
paging.

The Build group includes native stairs, solid walls, doorway wall openings and
window wall openings. World includes the straight curbside road/curb/walk
section. Forms includes the profile Sweep. Choosing one opens a draft in the
same scrollable panel rather than creating geometry immediately. Enter dimensions
in metres and select Create; Cancel leaves your scene unchanged. A rejected
request leaves the draft available for correction. The resulting part is an
editable native mesh registered in the existing Scene Document and asset
workflow; raw parametric draft fields are not a second persistent scene state.

Sweep supports an ordered closed profile contour in XY and an open polyline
path in XYZ. Switch Profile / Path, select Previous / Next, edit point
coordinates, Add point or Remove, and choose guide direction, capped/open ends
and smooth/flat sides. A newly added point initially duplicates its predecessor;
edit it before creating. At least three contour points and two path points are
required. The guide must not be parallel to the first path segment. This native
slice rejects invalid contour/collapsed or locally folded faces but does not
solve all distant self-intersections, closed trajectories or variable profiles.
Gameplay's Audio Emitter is a scene point rather than a mesh part; close any
open native asset document before adding it, and assign its clip via Object Details.

- Clicking a row selects the object.
- Hidden objects remain listed and show a hidden state.
- The selected row identifies the current object.
- Editable visible unlocked selections show the yellow viewport transform highlight.
- Locked objects remain selectable and inspectable without the transform highlight or gizmo.
- Ground begins locked.
- Unlocking Ground requires an explicit Object Details action.
- Selection overlays remain clipped to Scene View.
- Paging keeps all sample objects reachable in short docks.

Startup has no selected scene object. Object Details, Physics QA, Diagnostics, and the compact strip report that state directly.

### Object Details panel

Object Details reports:

- name;
- tag when available;
- visibility;
- position;
- scale;
- a **Transform** group with editable world Position, Rotation (degrees), and
  Scale fields for registered scene objects;
- object purpose;
- mesh summary;
- material summary;
- texture/fallback summary;
- interaction eligibility.

Full material detail also exposes:

- effective material description;
- shared definition identity;
- instance override values;
- semantic texture dependencies;
- transactional reimport status.

Safe object actions include:

- visibility changes;
- Focus Camera;
- Reset Transform;
- Print Object Info.

Transform fields hold pending values until **Apply**. Apply publishes the
complete transform through the normal Game Authoring operation and its undo
history. **Revert** discards pending field edits and restores the last
authoritative transform. Transform editing is unavailable while Play is
active or when the selected object is not registered and editable through Game
Authoring.

## Game authoring and Play

In the Game authoring context, registered Scene Document objects expose authored Physics and Interaction groups.

### Authored Physics

Current fields include:

- enabled / disabled;
- Static / Dynamic body type;
- Box / Sphere shape;
- Trigger / Solid Collider.

These fields are Scene Document authoring data.

### Authored Interaction

Current fields include:

- enabled state;
- authored prompt.

### New Scene

In Game Authoring, **New Scene** is available from the Actions group without selecting an object. If the Scene Document, Terrain, or project startup-scene selection has unsaved changes, the shared Save / Discard / Cancel prompt protects them before replacement. If all three are clean, the new scene opens immediately. Cancel retains the current scene and edits. In this prompt, Tab and Shift+Tab (or Down and Up) move visible focus through Save, Discard, and Cancel; Enter activates the focused choice, and Escape cancels. No choice is preselected for Enter when the prompt opens or reopens. New Scene creates an empty, unsaved scene with the normal camera and default environment and clears the selection; it does not modify the previously saved scene file.

The new scene has no saved path. Save and Reload fail closed until a path exists; use **Save As** to choose a project-relative scene path. A successful Save As writes the new `.hscene` file and selects it as the project's startup scene.

### Open Scene

In Game Authoring, choose **Open** from the Actions group. Henka asks before replacing the current document. Cancel keeps the active scene and its edits. Confirm loads and validates the selected scene as an isolated candidate before switching; an invalid, missing, or unsupported scene leaves the current document active and reports the failure.

The Open Scene form lists project-relative `.hscene` files in a bounded,
deterministically sorted catalog. Use its refresh control to rescan and its
page controls to browse results. Type a path fragment to filter the catalog;
selecting an entry fills the path field, and clearing the field restores all
results. If the catalog is unavailable, enter a project-relative `.hscene` path manually.

Choose a scene in the Open Scene form and select **Startup** to stage it as the
project's startup scene without changing the currently open document or its
saved file. The pending selection participates in Save / Discard / Cancel when a
scene transition or window close is requested: Save commits the project setting,
Discard restores the saved selection, and Cancel keeps the pending selection.
**Open** changes only the active document and leaves the startup selection
unchanged. **Save As** also selects the newly saved scene as the project startup
scene.

### Move Scene

In Game Authoring, choose **Move** from the Actions group. Select a saved scene
from the project catalog, then enter or choose a different project-relative
path that does not already exist. Confirm moves the scene file; it does not
overwrite an existing destination. If the scene is the project's startup
scene, the startup path is updated in the same transaction. If it is the
active scene, the editor keeps its current in-memory edits and switches the
active path after the move succeeds. A manifest replacement failure restores
the original file and active path while preserving the authoring state, so the
operation can be retried after the failure is resolved.

### Duplicate Scene

In Game Authoring, choose **Duplicate** from the Actions group. Select a saved
scene, then enter or choose a new project-relative `.hscene` path. Choose
**Copy** to create the duplicate. An existing destination is never replaced.
The operation copies the saved file; if the active scene has unsaved edits,
those edits remain in the active scene and are not included in the copy. The
active scene, project startup-scene selection, and current authoring state do
not change.

### Delete Scene

In Game Authoring, choose **Delete** in Open Scene, select a saved scene, and
review the confirmation before choosing **Delete Scene**. **Keep Scene** cancels
without changing the file, catalog, active document, selection, or project
settings. Confirm removes only the selected `.hscene` from the project. The
active scene and the configured startup scene cannot be deleted; open another
scene before deleting the active file, and choose and save a different startup
scene before deleting the current startup file. Scene deletion is permanent and
is not available through Undo.

### Scene save/reload

The Actions group provides **Save**, **Save As**, and **Reload** for confined `.hscene` documents. Save As requires a new project-relative path and does not overwrite an existing scene; use Save to update the active scene. Save As also updates the `henka.project` startup-scene selection. The scene and manifest are staged as one project-save transaction: a manifest commit failure rolls back the scene file, and the active document path changes only after the transaction succeeds. If the filesystem cannot complete rollback, the product reports the remaining scene or recovery path.

Standalone manager-owned material definitions assigned to scene objects are
saved by canonical material identity and rebound on reload when the project
asset manager has that definition available. Unsupported or unresolved
material identities fail closed; the definition is not silently copied into
inline document state. Scalar and render-state overrides on a manager-owned
material instance are saved with that identity and overlaid after the
definition is rebound. Texture or terrain dependency overrides remain
unsupported by this document path and fail closed rather than losing their
asset authority.

### Unsaved scene changes

When the Scene Document, Terrain, or project startup-scene selection has
unsaved changes, New, Open, Reload, and closing the editor ask whether to
**Save**, **Discard**, or **Cancel**. Cancel keeps the active document and
pending setting. Discard continues the requested transition without saving the
changes. Save continues only after the scene, Terrain, and pending project
setting have been saved successfully; if saving fails, the current document
and unsaved setting remain available. An untitled scene has no save path, so
use **Save As** before choosing Save in a transition prompt.

While Play is running or paused, scene authoring edits, scene save/reload, and other scene mutations are rejected. A window-close request remains available: if authored Scene Document, Terrain, or project startup-scene settings are dirty, it uses the same Save / Discard / Cancel choices. Choosing Save stops Play before saving; Cancel keeps the editor open and leaves the active scene and pending setting intact.

### Play lifecycle

`Start Play` creates:

- an independent runtime scene clone;
- bounded runtime bodies from authored values;
- runtime behavior state;
- persisted Audio emitters through the production Play path when configured.

Available controls are:

- Start;
- Pause;
- Resume;
- Step;
- Stop.

Stop destroys runtime Play state and leaves authored transforms, visibility, and document values unchanged.

## Scripting source panel

Object Details provides bounded:

- `Add Lua`;
- `Add HenkaScript`.

Each action creates a confined project-relative source template and attaches it transactionally to the authored object. Existing source files are not overwritten.

Save Scene is required to persist the attachment.

The source panel supports:

- compiler-backed editing;
- diagnostics;
- Save;
- Revert;
- Reload.

Reload uses the Play-session runtime seam while Play is running or paused and reloads persisted source through the non-Play path when Play is inactive.

Failed candidate reload preserves the active behavior. Compiler/backend line, column, and message diagnostics are retained for the failed candidate.

Exported properties and debugger presentation remain future work.

## Physics QA

Physics QA is an opt-in fixed-step rigid-body demonstration. Body, contact, and event counts use separate rows. The Body Rule explanation wraps to the available width, and control groups reflow into additional rows when their measured labels do not fit the panel.

Available controls and diagnostics include:

- Enable;
- pause/resume/step/reset;
- gravity;
- body type changes;
- Make Dynamic + Drop;
- impulse actions;
- velocity clearing;
- camera raycasts;
- collision/trigger events;
- collider overlays;
- contact overlays.

`Make Dynamic + Drop` activates only the selected supported body at its current transform. `Enable` starts the arranged multi-body demonstration.

Supported current collider types are:

- sphere;
- axis-aligned box;
- plane.

Body behavior:

- Static bodies ignore gravity, force, and impulse motion.
- Dynamic bodies fall and respond to physics.
- Kinematic bodies ignore gravity and move through explicit tool/code movement.

Collider/contact overlays are separate from selection highlighting and remain clipped to Scene View.

Fixed substeps commit atomically. Allocation failure and numeric-range failure preserve prior bodies, contacts, events, pair history, accumulator, and linked scene transforms. No partial event or scene update is published.

With a bound Textured Cube physics body, use Extrude and Undo and inspect Physics QA to verify that collider bounds follow evaluated authoring bounds.

## Terrain tools

Utility > Terrain exposes current Terrain editing and dependency inspection.
The starter scene reports no terrain content until `Create Terrain` is chosen.
That action is the ordinary user-facing entry point for creating terrain and
activating its streaming, rendering, collision, and editing services.

### Material layers

The live manager-owned layer set contains:

- Grass;
- Dirt;
- Rock;
- Wet.

The Material layers section reports, for base color, normal, and metallic/roughness textures:

- dimensions;
- GPU format;
- resident mip count;
- total mip count.

This is read-only dependency inspection. Complete viewport material-preview authoring remains future work.

### Terrain editing

Choose `Create Terrain` before using the terrain brush in a clean starter
scene. Existing authored or loaded terrain content can use the same tools
without a startup-only fixture path.

Current buttons include:

- Raise;
- Lower;
- Flatten;
- Smooth;
- Paint.

Brush controls include:

- radius;
- strength;
- material layer;
- falloff.

Normal editor use can place the brush from viewport Terrain ray picking. When Terrain and a scene object both produce valid hits, the nearest valid hit wins.

Height edits use the bounded collision-runtime queue for the full edit footprint and neighbor coverage. Paint-only edits do not rebuild collision.

Dirty CPU-resident Terrain regions autosave transactionally every ten seconds. Failed saves remain Dirty and can retry later.

The automated smoke path uses a fixed repeatable sample center.

## Workspace docking and detached windows

### Docking

`DRAG` marks a live panel header.

To dock a panel:

1. drag the header;
2. move over a valid left/right dock outline;
3. release.

Panels can stack in an occupied side dock.

Release away from valid dock outlines to detach the panel into a separate OS-level window.

### Detached windows

Detached production panels support:

- matching controls;
- OS frame move/resize;
- bounded saved placement;
- safe close-to-redock;
- explicit dock-return control;
- title-bar drag-back recognition when a focused detached window enters the main-window envelope;
- the same wheel and scrollbar behavior through the detached input path.

Close returns the panel to its last valid dock.

`Open Native Panel Test` creates a separate native test window that reports:

- engine/native identifier;
- focus;
- size;
- last routed event;
- close guidance.

Scene View remains the main viewport and is not detachable yet.

### Dock resizing and layout slots

- Drag the narrow bars beside Scene View to resize occupied docks.
- `Save Custom` / `Restore Custom` manage the primary named workspace.
- Studio and Assembly provide two additional bounded local layout snapshots.
- Restoring a slot redocks detached panels before applying the snapshot.
- `Tab` / `Shift+Tab` cycles focus across visible workspace panels.
- With Scene Objects focused, Up and Down move keyboard focus without changing the active object. Hierarchy rows and reachable page buttons come first, followed by the visible creation tiles and then category choices. Enter selects a focused row or creates the focused primitive through the same action as a pointer click. At a page boundary, focus the available Prev or Next button and press Enter; the new page starts without a stale row focus. The hierarchy remains a parent-first view of the scene (row-level expand/collapse is not yet available).
- The focused header shows a green accent.
- Merged workspace tabs can activate, reorder, and accept dropped panels.
- Tools > Undo Layout / Redo Layout operate on bounded workspace history.
- With panels visible, `Ctrl+Z` undoes layout and `Ctrl+Y` or `Ctrl+Shift+Z` redoes it.
- Reset Layout restores default topology and disclosure/scroll state, redocks detached panels, and preserves valid named layout slots.
- Divider and splitter hover uses matching system resize cursors.

### Scroll behavior

Tools Main and Object Details use fixed headers with bounded scrollable bodies.

Property groups have:

- stable internal identity;
- persisted expanded/collapsed state;
- recomputed scroll extents after collapse/resize.

Wheel and continuous touchpad deltas remain with the panel body while hovered. Scene View retains wheel ownership for camera navigation, including fractional two-axis touchpad scrolling when Orbit/Pan is selected. Ctrl+scroll always zooms; Alt+scroll orbits; Shift+scroll pans. Native SDL pinch events zoom when the gesture begins inside unobstructed Scene View; unsupported drivers retain Ctrl+scroll. Physical precision-touchpad pinch delivery on Windows remains a separate hardware acceptance gate.

Object Details supports bounded **Up** and **Down** property-group reordering. Authoring is pinned to the top when a native-editable object is selected, and unavailable movements are not shown. The order is presentation-only and persists independently of selected-object state. The action labels retain their full readable size in compact layouts.

## Diagnostics

The compact strip under Scene View reports live interaction state, including:

- active tool;
- selection;
- selection-highlight state;
- pointer ownership;
- gizmo state;
- hover state;
- drag state;
- rejection state;
- hovered panel/header state;
- workspace drag state.

Full Diagnostics reports additional:

- viewport-local cursor state;
- selected-object validity;
- gizmo-model validity;
- overlay primitive count;
- hovered handle;
- active drag target;
- last rejected interaction reason;
- last Action API result;
- native test-window open/focus/size state;
- active shading/exposure state;
- texture-residency bytes;
- configured texture budget;
- residency queue depth;
- active texture pin count;
- stale-request cancellations;
- readable source-failure bytes;
- unknown-size request/source failure counts.

Transform QA provides direct move, rotate, scale, and reset controls using the selected real object and the normal Action API.

`Object Use` reports the selected object's interaction prompt and range. It is separate from transform and gizmo state.

## Viewport shading

Scene View owns explicit shading modes:

- Wireframe;
- Solid;
- Material Preview;
- Rendered.

### Wireframe

Wireframe draws neutral geometry edges without texture sampling.

### Solid

Solid draws neutral filled surfaces.

### Material Preview

Material Preview evaluates supported metallic-roughness materials under stable editor lighting and the shared linear HDR-to-display presentation. It does not consume scene lights, scene environment/IBL, or reflection probes.

### Rendered

Rendered uses scene lighting and the active environment and includes:

- transactional IBL from supported HDR environments;
- bounded local reflection-probe capture;
- ordinary and box-projection local probe sampling;
- two fitted directional shadow cascades;
- one bounded spot shadow map for the first enabled spot;
- one bounded 256² point-shadow cubemap for the first enabled point light;
- exposure;
- bloom;
- bounded depth-neighborhood ambient occlusion;
- camera/object motion history reprojection;
- current-depth consistency rejection;
- ACES-fitted final tone mapping.

One changed local reflection probe is captured at a time using deterministic six-face views. Probe sampling is disabled during capture. Shared IBL remains available when local capture is unavailable.

Enabled probe volumes can be visualized as a non-scene editor overlay. Box-projection probes receive distinct presentation.

### Transparency

Blended materials render after opaque and masked geometry through a bounded 4,096-item back-to-front queue.

Overflow uses deterministic entity order.

The current transparency model is sorted straight-alpha blending. Order-independent transparency is not implemented.

### AO and temporal state

The AO term is a bounded four-direction, two-sided, multi-step view-space horizon search with:

- radius;
- thickness;
- falloff;
- bias;
- intensity;
- depth-agreement edge confidence.

Temporal AO history, multi-frame denoise, and production GTAO validation remain unfinished.

Rendered temporal presentation includes:

- camera/object reprojection;
- depth-neighborhood rejection;
- reactive handling for transparency, transmission, and emissive pixels;
- history clamping;
- bounded sharpening;
- fallback/invalidation diagnostics.

Production TAA validation across cuts, resize, disocclusion, and moving-object cases remains unfinished.

HDR target size, generation, completeness, shadow resolution, and resize failure are exposed through engine diagnostics.

Unlit materials bypass lighting. Reserved procedural materials remain unavailable until implemented. Helper overlays keep their own materials. Mode changes preserve scene materials. The renderer restores a filled polygon baseline before UI and detached-window presentation.

### Legacy wireframe API

Enabling the legacy wireframe API selects Wireframe. Disabling it restores the last valid non-Wireframe mode.

The Sandbox stores the authoritative mode under `ui.scene_view.shading_mode`. `wireframe_enabled` migrates only when the new key is absent.

### Material inspection

Standard Object Details and Object Info show the selected effective material description.

Object Info also reports borrowed semantic texture dependency count.

Imported scene entities can use bounded persistent material instances with:

- identity-routed Reimport;
- dependency inspection;
- revision refresh;
- per-override reset;
- reset-all.

Text-entry import, drag/drop, material-file authoring, and a dedicated dependency-graph panel remain future work.

## Stress and validation modes

### Terrain stream stress

Run:

```text
henka_sandbox3d.exe --terrain-stream-stress
```

The check:

1. seeds or reuses four procedural regions under local `terrain-sandbox-v2`;
2. verifies a bounded one-region CPU/physics/render window around the active camera;
3. moves from `(0,0)` to `(2,0)` and `(2,2)`;
4. returns to the starting region;
5. verifies rendered return on both axes;
6. verifies bounded collision-patch overlap on return;
7. reports request failures and resident-region capacity.

The active camera region receives priority for bounded collision coverage.

This is a runtime foundation check. Residency-wide collision coverage, broad-world streaming, and human visual approval remain outside its current scope.

### Physics smoke

Run:

```text
henka_sandbox3d.exe --physics-smoke-test
```

This opt-in command initializes the production scene and validates six real
scene-linked bodies. It covers static, dynamic, and kinematic body modes,
fixed-step motion, collision and trigger events, raycast, and world reset. It
exits after the deterministic scenario completes and does not save local
Sandbox settings.

### Authoring checks

Useful manual authoring checks include:

- select multiple Textured Cube faces and verify authored IDs track visible topology;
- run Extrude / Inset / Bevel / Subdivide / UV operations and verify source, render, bounds, and history remain connected;
- Save Source, edit, Reload Source, and verify transactional replacement;
- Make Editable on Giraffe or Rocket and verify generic component editing;
- hide an object and verify transform lock;
- show it again and verify unlock remains explicit;
- use Physics QA to verify collider bounds after authoring changes;
- exercise Own Material, Undo Mat, Redo Mat, Save Project, and Reload Project.

### Workspace checks

Useful manual workspace checks include:

- `F4` panel visibility;
- `F5` Standard / Focus Viewport;
- dock/undock;
- side-dock stacking;
- detached move/resize;
- close-to-redock;
- title-bar drag-back;
- splitter resize;
- Save/Restore Custom;
- Studio/Assembly slots;
- layout Undo/Redo;
- tab cycling and reordering;
- Reset Layout recovery.

## Packaged runs

Packaged Windows output includes this help file beside the executable.

Packaged runs also include:

- `user/sandbox3d.settings` for local Sandbox settings;
- `PACKAGE_INFO.txt` for package identity/provenance;
- runtime Development/Packaged mode reporting.

The packaged folder is intended to remain usable after being copied away from the repository root.

## Current limitations

The Sandbox is Henka's integrated editor and a packaged end-to-end validation
target. Its current workflows are bounded, and product maturity remains in
progress.

### Asset and model limits

- Built-in meshes, bounded OBJ, and bounded glTF paths are available.
- OBJ supports positive/negative indices and triangle, quad, and bounded n-gon fan triangulation.
- glTF supports the documented bounded geometry, node hierarchy, and shared PBR material path.
- OBJ material libraries remain unsupported.
- Concave-polygon correction beyond basic fan triangulation remains unsupported.
- Bounded native skeletal animation, skin binding, and morph preset authoring are available. General glTF skeletal/skin/morph import and complete character production remain unsupported; see the [character authoring boundary](../character-authoring.md) and [model loading limits](../model-loading.md).
- Broader hierarchy organization remains future work beyond the current
  bounded parent, unparent, and reparent controls and their Scene Objects / Object Details projections.

### Save and project limits

- Local settings use a small key/value format.
- Separate save-data foundations cover scene ID, camera pose, and simple flags.
- Complete shipped-game save systems remain future work.
- Broader scene/project authoring remains future work beyond the current
  bounded New Scene, Save/Save As, Open, Reload, and manifest-selected startup
  workflows.

### UI and 2.5D limits

- The current UI is a bounded Sandbox/editor control layer.
- Complete runtime Game UI remains future work.
- 2.5D currently provides camera foundations.
- Dedicated 2D sprite, texture-region, animation, tile-layer and planar-physics runtime APIs are available, with optional experimental workbenches. They are not yet integrated as a normal Sandbox 2D editor mode. Hybrid layers, parallax and movement-plane constraints remain future integration work. See [2D foundations](../2d-foundation.md).
- Advanced procedural sky, weather tracks and astronomical clocks have runtime foundations and an optional experimental workbench. The normal Sandbox does not yet expose their complete production authoring and playback workflow. See [advanced sky and weather](../advanced-sky-weather.md).

### Workspace and transform limits

- Production panels can detach into native windows.
- Scene View is not detachable yet.
- Move and Rotate use world axes. Scale keeps its uniform center handle and
  offers X, Y, and Z handles aligned to the selected object's local axes.
- Manual desktop QA remains required for gizmo feel, hover clarity, orbit/pan feel, detached-window interaction, and general viewport ergonomics.

### Physics limits

- The bounded 3D Physics runtime supports sphere, upright capsule, axis-aligned box, explicit oriented box, plane, static heightfield and static triangle-mesh colliders. The authored Scene Document covers sphere, axis-aligned box, upright capsule, oriented box and bounded static native-source triangles; select the explicit Oriented Box in the Physics shape cycle for a rotated box collider in Play. An eligible saved native material-only mesh also offers Triangle Mesh after Oriented Box; unsupported metadata remains outside that shape cycle. The project owner validates the current source and sidecar again at admission and Play. The collider offset remains world-space; a hinged door needs separately validated rotation and pivot control. See [3D Physics](../physics.md) for shape-pair restrictions.
- Advanced collider/solver features remain future work.
- Manual desktop QA remains required for collision feel and debug-overlay readability.

### Console

The packaged Windows Sandbox does not create a separate console window. In-window utilities and status provide the primary viewer workflow. Launchers that redirect standard streams can still capture logs, warnings, and automated checks; MCP stdio uses its redirected protocol streams.

More UI detail is available in [ui.md](../ui.md).

For step-by-step manual verification, use [qa/sandbox3d-manual-checklist.md](../qa/sandbox3d-manual-checklist.md).
## Prefab Authoring

The bounded Prefab workflow is available through the normal editor surfaces:

- select an ordinary authored object and use **Object Details > Authoring > Create Prefab**;
- use **Asset Browser > Place Prefab** or **Place Under Selected** to create a mapped instance;
- select a Prefab member and use **Apply Edits** to persist supported transform/material edits as instance-owned Scene Document overrides;
- use **Revert** to restore supported values from the current Prefab source;
- use **Unpack** to keep the live authored objects while removing Prefab provenance;
- use **Delete Instance** to remove the complete mapped instance.

Apply does not silently rewrite the reusable `.hprefab` source. Instance Apply/Revert participates in the existing Game Authoring undo/redo authority. Unsupported or ambiguous provenance fails closed.

### Play a saved project

Run `HenkaSandbox3D.exe --play-project "C:\Games\MyProject"` from the
package directory. Choose the directory containing the Henka project.
The player opens the startup scene in Rendered mode. It uses a separate
Play scene and leaves the editor closed. Move with WASD, hold the right
mouse button to look around, or use the arrow keys to look without a mouse
button held. The default continuous keyboard look rate is 90 degrees per
second; diagonal look does not accelerate. Tab, the default keyboard binding
for the existing mouse-capture action, toggles continuous relative mouse look
without holding a button. Esc first releases active capture; Esc again exits
and follows the existing progress-save contract. Press F to interact.
Dialogue, admitted route transitions and recreational modes release capture
and retain their own input ownership; look input does not leak into those modes.
Capture does not automatically resume after them. If the platform cannot
engage relative capture, keyboard look remains available.
For an explicitly bound first-person player, a standard SDL-mapped gamepad
can move proportionally with the left stick and look with the right stick.
The initial mapping uses a radial 0.16 dead zone and the default right-stick
rate of 2.8 radians per second. Held keyboard movement and arrow-key look
take precedence. The active device must return to neutral after focus loss,
connection or remapping; movement is admitted only in gameplay, never in
editor tools, a modal dialog, a route-release frame or a recreational mode.
The south face button activates the owned player's jump and the west face
button activates the existing interaction action. Keyboard F and the
existing jump binding remain available. Controller input is disarmed when
tools, modal dialogue or scene transitions take ownership, and held sticks
must return to neutral before gameplay resumes. Navigation of dialogue
choices and recreational controls is still keyboard/mouse-specific. For a legacy controller missed by SDL mapping,
the native API also supports explicit raw device diagnostics and an
instance-owned, user-measured four-axis/button/hat layout. The standard
mapping remains the default; the raw layout is never guessed from a device
name. Persisted calibration, graphical raw-mapping controls, physical
Windows device validation and complete controller-only UI are not yet
accepted.
Without an explicit player binding the historical free camera remains active
and can pass through walls. For an opt-in first-person controller, configure
these optional settings in the project's existing `henka.project` file:

```text
player_mode=controller
player_controller_id=1
player_eye_height=0.65
```

Use the actual startup-scene document ID of an authored root object with a
Character Controller, not an object name or the first available controller.
The example ID and eye height are illustrative; eye height is a finite
world-Y offset from that actor. WASD then uses camera-relative, pitch-independent
planar input, the camera follows the physics actor, and F excludes that actor.
Other controllers continue physics without receiving the same global movement.
Assigning this project binding is currently manifest configuration, not a
complete editor player-setup workflow. Editor Play also follows the configured
actor: start Play, hide Tools with F4, move with WASD, use the right mouse
button or arrow keys to look, and press F to dispatch an interaction. While Tools are
visible, the configured player receives neutral gameplay input. Stop restores
the prior editing camera and does not change authored transforms. Editor
dialogue presentation and cinematic control transitions are separate
integration work. If the binding points to a missing or invalid controller,
Play fails without mutating the authoring scene. Changing
the bound startup path requires explicit rebinding; the existing scene move
transaction retains its identity. For free-camera projects omit the three
settings. Player meshes may be configured not to render from inside the
first-person eye. [Standalone dialogue bindings](../dialogue-project-play.md) are separate from
player control. Runtime scene changes and automatic campaign persistence are
not implied by either.

For optional scene-local progress, launch
`HenkaSandbox3D.exe --play-project "C:\Games\MyProject" --progress my-game chapter`.
Reuse the same stable project ID and slot. Escape outside dialogue saves
committed State and exits; Escape inside dialogue cancels it. Ordinary
window close or an interrupted/failed session does not save. See
[Standalone progress](../project-player-progress.md) for the user-data
location, lock behavior and restart scope.

For automated testing, `--check-project` opens the same project hidden,
steps Play once and checks the rendered draw count and resource drops.
It requires a visible subject in the saved view. A successful check does
not evaluate visual quality or guarantee that every level is playable.
