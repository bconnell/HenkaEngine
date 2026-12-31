# Sandbox 3D Manual Checklist

Use this checklist when you want to confirm that `henka_sandbox3d` is visually readable and that its basic controls still behave as expected.

Sandbox is the integrated editor. Normal startup and explicit reference/test
fixtures are separate paths; do not treat a Showcase capture as the ordinary
default scene.

## Before you start

- Build the project from the repository root.
- Make sure the sandbox executable exists.
- Run the sandbox from the repo helper script so the local assets resolve correctly.

## Launch

```powershell
.\scripts\run_sandbox3d.ps1
```

For application-only evidence of the normal model showcase plus the same-camera
Solid, Material Preview, and Rendered comparison, run:

```powershell
.\scripts\capture_visual_evidence_windows.ps1 -IncludeStartupShowcase
```

This waits for the application CAPTURE_READY metadata before capturing each
shaded mode. It writes generated images plus per-mode logs under the local
evidence root returned by `Get-HenkaEvidenceRoot`; it does not add them to the
repository. `-IncludeStartupShowcase` explicitly loads the Showcase reference
fixture and does not describe ordinary startup content.

## Packaged executable test

1. Run:

   ```powershell
   .\scripts\package_sandbox3d_windows.ps1
   ```

2. Resolve and open the package root:

   ```powershell
   . .\scripts\henka_script_common.ps1
   $repoRoot = (Resolve-Path .).Path
   $packageRoot = Get-HenkaPackageRoot -RepositoryRoot $repoRoot
   Invoke-Item $packageRoot
   ```

3. Double-click `HenkaSandbox3D.exe`.
4. Confirm the window opens and the scene loads from the packaged `assets/` folder.
5. Confirm no separate console opens, the in-window help is accessible, and `docs/help/sandbox3d.md` is present beside the executable. Confirm diagnostic output separately using a launcher with redirected standard streams.
6. Confirm there are no unexpected shader, texture, model, or asset path errors.
7. Confirm the missing-texture and missing-model examples still use the intended fallback visuals.
8. Change `F1` or `F3`, exit cleanly, and confirm `user/sandbox3d.settings` is created under `$packageRoot`.
9. Run the package script again and confirm the `user/` folder is preserved by default. On the first run after moving package output to `_local`, the old `out/HenkaSandbox3D/user/` contents are copied into the new package without modifying the legacy source.
10. If you intentionally test `-ResetUserData`, confirm the settings file is removed only when that switch is used.
11. Confirm the sandbox panels are visible in the packaged run before pressing `F4`.
12. If you want a quick automated packaged check first, run:

   ```powershell
   .\scripts\check_packaged_sandbox3d_windows.ps1
   ```

## Visible UI verification

1. Run:

   ```powershell
   .\scripts\package_sandbox3d_windows.ps1
   ```

2. Launch `HenkaSandbox3D.exe` from `$packageRoot`.
3. Confirm the startup help says `F4` hides or shows the in-window panels.
4. Confirm `PACKAGE_INFO.txt` under `$packageRoot` was refreshed for the current package.
5. If there was no existing packaged settings file or you used reset user data, confirm the UI starts in a docked scene-first layout with a dedicated viewport and no selected scene object.
6. Confirm Ground is not highlighted on startup.
7. Confirm Debug Grid is not highlighted on startup.
8. Confirm Object Details, Physics QA, Diagnostics, and the compact strip report no selected object on startup.
9. Confirm the scene renders inside its own viewport region.
9a. Confirm the startup camera frames the meaningful scene content straight ahead; it should not restore an old down-left transient pose.
10. Confirm docked panels do not cover scene graphics.
11. Confirm the main scene objects remain visible while the UI is open.
12. Press `F4` and confirm the visible UI appears or hides as expected.
13. With the panels hidden, confirm a small in-window recall hint appears inside the sandbox window.
14. Confirm the hint is readable and does not block the main object cluster.
15. Press `F4` again and confirm the panels return.
16. Press `F5` and confirm the layout switches between `Standard` and `Focus Viewport`.
17. Confirm `Focus Viewport` gives the scene the largest viewport while preserving the workspace shell.
18. Press `F5` again and confirm `Standard` restores Scene Objects and Object Details beside the viewport.
19. Confirm both layouts leave the dedicated Scene View usable.
20. Confirm `Reset Layout` restores a usable default.
20a. Save a Custom workspace after changing tabs, dock widths, or a divider; change to another preset, then restore Custom and confirm the validated topology returns.
21. Click `Open Native Panel Test` and confirm a separate OS-level window opens with visible ID, focus, size, and last-event content.
22. Move and resize the native test window, then confirm its displayed state updates and the main Scene View remains unaffected.
23. Click inside the native test window and confirm it does not select an object, start a gizmo drag, orbit, or pan the main Scene View.
24. Close the native test window and confirm only that window closes, then reopen it successfully.
25. Open the native test window again, use `Reset Layout`, and confirm the test window closes safely.
26. Drag the `Controls` header where `DRAG` is shown and release it over the right dock outline; confirm it docks on the right without covering `Utility`.
27. Confirm both right-side panels stay visible and usable after that cross-dock.
28. Drag `Controls` from the right and release it over the left dock outline; confirm it docks on the left without covering any left-side panel.
29. Drag `Utility` from the right and release it over the left dock outline; confirm it docks on the left without covering `Controls`.
30. Confirm both left-side panels stay visible and usable after that cross-dock.
31. Drag `Utility` from the left and release it over the right dock outline; confirm it docks on the right without covering any right-side panel.
32. Release `Utility` away from both dock outlines and confirm a separate native OS-level window opens.
33. Move and resize the detached `Utility` window outside the main sandbox frame and confirm it is not clipped.
34. Close detached `Utility` and confirm it safely returns to its last valid dock.
35. Repeat native detach and close-to-redock recovery for Controls, Scene Objects, and Object Details wherever `DRAG` is shown.
36. Drag each visible dock splitter and confirm the Scene View resizes without becoming unusable.
37. Confirm the debug strip reports hovered panel, panel header hover, panel move or resize state, dock target, and last workspace action.
38. Hover a divider, dock splitter, panel header, and floating resize corner; confirm the nearby hint identifies the available action and disappears while dragging or while a menu is open.
38. Confirm panel drag, resize, and splitter drag do not select objects or begin viewport tools behind the panel.
39. Confirm `Reset Layout` redocks panels and restores safe dock widths after moving and resizing them.
40. Confirm window resize keeps a valid viewport and workspace layout.
41. Confirm panel text is readable by eye.
42. Confirm panel background contrast is readable against the workspace.
43. Confirm the graphite and slate theme feels neutral and tool-focused.
44. Confirm the Tools panel `Main` and `Panels/Status` pages are readable and that page switching is obvious.
45. Confirm the Scene Objects panel can reach every current scene object through its page buttons or mouse wheel paging.
46. Confirm utility tabs are readable and the active utility state is obvious.
47. Confirm Help, Scene Legend, Object Info, Paths, Settings, and Diagnostics are usable in-window.
48. Confirm clicking docked or floating panels does not pick scene objects.
46. Left-click a visible object inside the viewport and confirm picking updates the selection.
47. Confirm the selected real scene object has a visible viewport highlight that follows the object.
48. Select Ground and confirm it uses one finite floor highlight, not doubled outlines or diagonal lines across the viewport.
49. Confirm selection highlight lines do not draw over Controls, Utility, Scene Objects, Object Details, or the bottom debug/status strip.
50. Click empty viewport space in Select mode or use Clear Selection and confirm the viewport highlight disappears.
51. Confirm Object Details and Diagnostics both report no selected object after deselection.
52. Confirm the selected object shows a visible gizmo in the viewport when a transform tool is active.
53. Confirm the compact strip continues to update viewport tool, highlight, gizmo, ownership, and workspace fields while panels are moved.
54. Open `Diagnostics` directly from Controls and confirm interaction fields update.
55. Confirm Object Details labels optional object interaction availability as `Object Use`, separate from transform status.
56. Open `Transform QA` and confirm direct move, rotate, scale, and reset controls visibly change the selected real object.
57. Click `Orbit` and left-drag more than once; confirm it remains repeatable after floating and redocking panels.
58. Click `Pan` and left-drag more than once; confirm it remains repeatable after floating and redocking panels.
58a. Switch back to `Select`, left-drag empty Scene View space past the small threshold, and confirm the view pans without needing a middle mouse button. A normal empty click should still clear selection instead of panning.
59. Use the mouse wheel or two-finger touchpad scroll over the viewport and confirm zoom works; wheel or touchpad scroll over a panel must not zoom the viewport.
60. Press `F` and `Home` and confirm camera framing and reset remain usable.
60a. Click Add Cube in the object tools and confirm the new cube appears as a solid lit object with filled faces, not only a selection or bounds outline.
61. Select `Textured Cube`, use Move X/Y/Z, Rotate X/Y/Z, and Scale, and confirm the selected object transforms after dock movement and resize.
62. Toggle `Hit Boxes` and confirm the viewport still shows handle regions used for hit testing.
63. Confirm Object Details updates after viewport manipulation.
64. Confirm no gizmo helper becomes the selected object.
65. Hide the selected object during a gizmo interaction and confirm it stops safely.
66. Confirm Reset Transform and Focus Camera still work after workspace changes.
67. Confirm `F4`, `F5`, `Escape`, and close-window behavior remain clean.
68. Confirm no named-engine comparisons appear in runtime text or packaged help.
69. Confirm the runtime and help do not present in-window panels as separate OS-level windows or imply that Scene View can detach.
70. Open Help and confirm the active control profile plus move, rotate, scale, axis, apply, cancel, snap, and fine-adjustment bindings are readable.
71. Select a cube, press `M`, move the mouse, and confirm move preview begins. Cancel with `Escape` and confirm the original transform returns.
72. Press `G` and confirm the alternate move binding starts the same action.
73. Press `R`, then `X`, `Y`, and `Z` in separate attempts; confirm the active rotation axis status changes and `Enter` applies the preview.
74. Press `S`, move the mouse, and confirm `Left Mouse` applies the preview while `Right Mouse` cancels safely.
75. Hold `Left Ctrl` during a transform and confirm stepped adjustment. Hold `Left Shift` and confirm finer adjustment.
76. With no modal or active operation, confirm `Escape` closes panels first and
    releases capture before requesting exit. With dirty Scene Document or
    Terrain state, confirm it opens Save / Discard / Cancel and `Escape` cancels
    without discarding.
77. Add a temporary custom profile using [editor-controls.md](../editor-controls.md), restart, and confirm its trimmed name and bindings appear in Help.
78. Corrupt a temporary controls version or key in a test package copy and confirm the runtime falls back to `Henka Default` without crashing.
79. In `Utility > Settings`, select each Editor UI Scale value (`100%`, `125%`, `150%`, and `200%`) and confirm text, controls, and hit regions update without clipping or overlap.
80. Change workspace presets and restore a saved layout; confirm the global Editor UI Scale is unchanged. Restart and confirm the chosen scale persists.
81. Treat operating-system display scale as a separate variable; changing Editor UI Scale alone does not prove non-100% OS-DPI support.

## Scene and project workflow verification

Use at least two saved `.hscene` files in a disposable project. Keep the
project's startup-scene choice distinct from the currently open scene.

1. Choose **New Scene** with a clean document and confirm it creates an empty,
   camera-ready scene without a saved path.
2. Confirm Save and Reload fail closed until the untitled scene is assigned a
   path with **Save As**.
3. Save the new scene under a new project-relative name. Confirm the scene
   name and object identity survive close/reopen.
4. Save a second scene. In Open Scene, select it and choose **Startup**;
   confirm the project manifest changes while the current scene and its saved
   file remain unchanged. Then use **Open** to open the first scene. Confirm
   the sorted scene catalog can be refreshed and paged. Type a path fragment to
   narrow the results and confirm the page resets; clear the field to restore the
   full catalog. Selecting an entry fills the path field, and Open changes only
   the active document. If the catalog is unavailable, enter the project-relative
   `.hscene` path manually.
5. Use **Reload** on a saved scene after editing it and confirm the saved
   content is restored.
6. Make the Scene Document dirty and exercise **Save**, **Discard**, and
   **Cancel** for New, Open, Reload, and window close. Cancel must retain the
   current scene and edits; Save proceeds only after persistence succeeds.
7. In Open Scene, select an inactive saved scene and choose **Delete**. Cancel
   the confirmation and verify the file, active scene, selection, and project
   settings are unchanged. Reopen the confirmation and delete the same target;
   verify only that scene file is removed and the catalog refreshes. Confirm the
   active and configured startup scenes cannot be deleted.
8. Repeat the transition checks with dirty Terrain state. Confirm both scene
   and Terrain changes are saved before a Save transition continues.
9. Start Play with a dirty authored document and request window close. Save
   must stop Play before saving; Cancel must keep the editor open and preserve
   the active state.
10. Confirm an invalid or missing Open target leaves the previously active
   scene and selection intact.
11. Close and relaunch the project from its normal project root; confirm launch
    loads the manifest-selected startup scene. Use **Open** to change only the
    active document, then choose a different **Startup** scene and confirm the
    pending selection changes without replacing the active document.

12. Select a different **Startup** scene and confirm the active document and its
    saved file remain unchanged. Request a scene transition and choose Cancel;
    confirm both the active document and pending startup selection remain.
13. Repeat the selection and transition, then choose Discard; confirm the
    transition proceeds and the saved `henka.project` startup selection is unchanged.
14. Select a different **Startup** scene and choose Save from the transition or
    close prompt; relaunch the project and confirm the selected scene opens as
    startup.
15. Use **Move** to relocate a saved non-startup scene to a new project-relative
    path. Confirm the source disappears, the destination opens through the scene
    catalog, and the startup-scene choice is unchanged. Confirm an occupied
    destination is rejected without overwriting its contents.
16. Move the active startup scene to a new path while it has an unsaved edit.
    Confirm the active path and startup selection follow the move, the edit
    remains available to save, and closing/reopening loads the moved scene.

## Physics QA Verification

1. Launch clean and confirm panels are visible automatically, Controls is visible, and `Physics QA` is reachable without pressing `F4`.
2. Click `Enable` and confirm the dynamic cube bodies and sphere-collider marker move under gravity.
3. Confirm moving bodies collide with the ground instead of falling through it in normal playback.
4. Click `Pause`, then `Step`, and confirm one fixed-step movement occurs while paused.
5. Click `Reset Demo` and confirm the test positions and velocities reset.
6. Toggle `Gravity` off and confirm dynamic motion no longer accelerates downward; restore it afterward.
7. Toggle `Colliders` and confirm sphere, AABB, plane, and trigger outlines correspond to the linked visible samples and do not draw outside the Scene View.
8. Toggle `Contacts` and confirm contact normal lines appear during collisions without becoming selectable or drawing over panels.
9. Select a dynamic physics-linked sample, use `Impulse Up` and `Impulse Forward`, and confirm visible movement and updated status.
10. Use `Clear Velocity` and confirm the selected body motion changes predictably.
11. Change a selected supported sample between `Static`, `Dynamic`, and `Kinematic`, and confirm the UI explains that only Dynamic bodies fall from gravity.
12. Use `Make Dynamic + Drop` on a supported moved body and confirm gravity runs and the body drops.
12. Use `Camera Raycast` while aiming toward a physics sample and confirm the latest-action result reports a hit or miss.
13. Confirm collision and trigger event reporting updates while bodies collide or pass through the trigger volume.
14. Pause physics, move a linked selected object with the gizmo or Transform QA, and confirm the body and object remain synchronized.
15. Confirm physics debug overlays do not become selected objects and do not interfere with gizmos.
16. With Physics QA active, repeat Move, Rotate, Scale, Orbit, Pan, Zoom, `F4`, `F5`, and Native Panel Test checks to confirm the existing baseline remains usable.

## Expected startup behavior

- A window opens with the title `Henka Engine Sandbox 3D`.
- Console help prints once at startup.
- The scene legend may describe optional sample/reference objects; those
  descriptions do not imply that the objects are in the ordinary startup scene.
- The sandbox keeps running until a clean close request is accepted. With dirty Scene Document or Terrain state, window close or `Escape` opens Save / Discard / Cancel; `Escape` cancels that prompt.
- If `user/sandbox3d.settings` is missing, the sandbox should still start with safe defaults.

## Expected scene examples

The normal startup should show a clean product-native starting scene:

- `Ground`: one editable restrained graphite plane with the normal surface material;
- the default sky/environment lighting;
- the editor grid as presentation, not showcase scene content;
- no `Showcase Giraffe`, `Showcase Rocket`, diagnostic primitives, or fallback samples.
- no terrain content until `Utility > Terrain > Create Terrain` is explicitly chosen.

Use the explicit showcase capture and regression workflows to inspect the Giraffe and Rocket reference assets.

Use `--primitive-gallery` when the engineering samples are specifically under test. In that opt-in mode you should be able to identify these additional examples:

- `Textured Cube`: centered in the scene.
- `Material Ball`: left side of the scene.
- `glTF Marker`: farther left, using the current glTF loading path.
- `Missing Texture`: right side, using the visible error-texture fallback.
- `Missing Model`: farther right, using the fallback mesh for a missing OBJ path.
- `Debug Grid`: floor reference for depth, scale, and movement.

## Expected controls

- `W A S D`: move across the scene
- `Q / E`: move down / up
- `Shift`: move faster
- `Mouse`: look around while mouse capture is active
- `Right Mouse / Tab`: toggle mouse capture
- `Left Mouse`: select or manipulate inside the viewport when mouse capture is released
- `F1`: toggle wireframe
- `F2`: print the scene legend again
- `F3`: show or hide the debug grid
- `F4`: show or hide the sandbox panels
- `F5`: switch Standard and Focus Viewport layouts
- `H`: print controls and the scene legend again
- `Escape`: cancel the active dialog or operation; otherwise close the UI, release mouse capture, and request exit. Dirty Scene Document or Terrain state opens Save / Discard / Cancel.
- Window close: close immediately when clean; dirty Scene Document or Terrain prompts for Save / Discard / Cancel

## Expected sandbox panel behavior

- Pressing `F4` opens panels titled `Controls`, `Scene Objects`, and `Object Details`.
- On a first packaged run with no existing settings file, the UI starts in a docked scene-first layout.
- The scene stays inside its own dedicated viewport when panels are visible.
- Opening the UI releases mouse capture.
- Mouse look pauses while the UI is open.
- `F5` switches Standard and Focus Viewport layouts.
- The `Tools` panel can toggle the debug grid and wireframe state with the mouse.
- The `Tools` panel keeps a visible in-window status area in both layouts.
- The `Tools` panel can switch between `Select`, `Orbit`, `Pan`, `Move`, `Rotate`, and `Scale`.
- Snap can be toggled for transform dragging.
- The `Hit Boxes` toggle can show the current gizmo hit regions.
- Docked panels stay outside the dedicated scene viewport in normal workspace modes.
- The `Controls` panel can adjust mouse sensitivity and camera speed with the mouse.
- The `Controls` panel can reset the camera, save settings, reset sandbox settings, print help, print the scene legend, and reset the panel layout.
- The `Scene Objects` panel lists the current scene examples by name.
- In Scene Objects, enter a bounded asset name, choose `New Asset`, and add
  Box, Cylinder, Cone, UV Sphere, and Quad Sphere parts through the generic
  primitive chooser. Save, close, and reopen the document; verify the manifest
  retains `HENKA_PRODUCT_NATIVE_AUTHORED` provenance and all five parts. Verify
  UV Sphere retains its triangular pole caps while Quad Sphere is a closed
  manifold made only from four-sided faces. Do not count this generic primitive
  proof as final Giraffe/Rocket production modeling.
- The `Diagnostics` utility reports current viewport, selection, and interaction state.
- The `Transform QA` utility can move, rotate, scale, and reset the selected object through direct controls.
- Clicking an object updates the `Object Details` panel.
- The `Object Details` panel can toggle visibility, focus the camera, reset the selected transform, and print object info.
- After selecting an imported `Showcase Giraffe` or `Showcase Rocket`, `Make Editable` exposes generic component and face tools; verify a visible selection can be moved, scaled, and extruded through `Extrude Selection`, then verify the changed mesh survives Save Project, Reload Project, and a later relaunch. Do not count imported fixture edits as proof that the fixture was authored from a blank Henka document.
- The `Object Info` utility shows the selected effective material description and the count of borrowed semantic texture dependencies; full in-panel material authoring remains outside this checklist.
- The `Object Details` panel shows tag and interaction state when those foundations are available.
- A selected object shows a visible transform gizmo in the viewport, and the visible handle matches the clickable region.
- Move, Rotate, and Scale mode handles should drag only inside the viewport.
- The visible handle under the cursor should be the handle that becomes active.
- Internal gizmo helper pieces should not appear as selected sandbox objects or visible standalone scene content.
- Gizmo dragging should stop safely if the viewport changes, the selected object becomes hidden, or the panels reopen mid-drag.
- Pressing `F4` again closes the UI.
- When the UI is closed, a small in-window hint reminds you that `F4` restores panels and `F5` changes layout.
- After the UI closes, `Right Mouse` and `Tab` can capture the mouse again.
- With mouse capture released, left-click can select a visible sample object or drag the active gizmo in the viewport.
- Picking should only respond to clicks inside the viewport.
- Pressing `Escape` while the UI is open closes the UI first.

## Expected fallback behavior

- The missing-texture example stays visible with the magenta checker fallback.
- The missing-model example stays visible with the fallback mesh.
- The sandbox should continue running after both fallback cases are logged.

## Expected resize behavior

- Resize the window wider and taller.
- The scene should remain visible and readable.
- The camera view should remain stable across the resize.

## Standalone saved-project controls (physical desktop/laptop)

Use an exact packaged native build and a disposable, owned project/save slot.
Record the build revision, input device (mouse or touchpad), OS display scale,
and whether the project uses a first-person controller or the historical free
camera. This section is distinct from the editor Scene View checklist above.

- Move using WASD and look using arrows only, including opposing and
  diagonal directions. Confirm no held mouse button is required. The
  keyboard look rate is time-scaled; diagonal input must not rotate faster.
- Hold the right mouse button for the existing momentary look behavior.
  Release it, then use the configured keyboard capture action (Tab by
  default). Confirm mouse/touchpad look without holding a button.
- Press Escape once while captured, confirm capture releases without
  ending Play, then press Escape again and check the expected progress save.
- While captured, enter a project's dialogue, admitted travel or supported
  recreational interaction. Confirm capture releases; the mode owns its
  inputs, and returning to ordinary Play does not automatically recapture.
  A denied route attempt must not release ordinary Play capture.
- Verify controller collision and interaction still behave after both
  keyboard and pointer look; reopen the same disposable save as applicable.
- Switch away from and back to the window while moving/looking, then check
  for stuck input, unexpected pointer capture or an unintended exit. Record
  any failure; this is a physical QA check, not a promise of a supported
  focus transition.
- Separately enter editor Play with a valid project controller, hide Tools,
  use directional look and WASD, then reopen Tools and Stop. Confirm Tools
  own input and Stop restores the editor camera and authored transforms.

Record Pass, Needs Review, Fail or Not Applicable for each check, and distinguish
actual device behavior from automated input injection.

## What to record

Mark each item as `Pass`, `Needs Review`, or `Fail`.

- Window title is correct
- Optional primitive-gallery Textured Cube is visible when that fixture is selected
- Ground is visible
- Optional primitive-gallery Material Ball is visible when that fixture is selected
- Optional primitive-gallery OBJ Marker is visible when that fixture is selected
- Optional primitive-gallery Missing Texture fallback is visible when that fixture is selected
- Optional primitive-gallery Missing Model fallback is visible when that fixture is selected
- Debug grid is visible
- Lighting keeps the scene readable
- `W A S D` movement works
- `Q / E` vertical movement works
- `Shift` speed increase works
- `Tab` toggles mouse capture
- `Right Mouse` toggles mouse capture
- Mouse look works
- Pitch clamp feels correct
- `F1` wireframe toggle works
- `F2` scene legend prints again
- `F3` debug grid visibility toggle works
- `F4` sandbox panel toggle works
- UI panels appear and are readable
- Controls feel lighter and less cramped
- Toggle labels and `ON` or `OFF` text are clear
- UI releases mouse capture when opened
- Scene Objects panel appears
- Object Details panel appears
- Object selection updates the details panel
- UI grid toggle works
- UI wireframe toggle works
- UI mouse sensitivity controls work
- UI camera speed controls work
- UI reset camera works
- UI save settings works
- Editor UI Scale offers `100%`, `125%`, `150%`, and `200%`; restoring a
  workspace layout leaves it unchanged
- Editor UI Scale persists after restart. OS display scaling is a separate
  setting and validation dimension.
- UI reset sandbox settings works
- UI visibility toggle works
- UI focus camera works
- UI reset transform works
- UI gizmo mode tabs work
- UI snap toggle works
- Viewport move gizmo works
- Viewport rotate gizmo works
- Viewport scale gizmo works
- Viewport uniform scale handle works
- Viewport X, Y, and Z scale handles change only their matching local scale
  component and follow the selected object's orientation
- Visible handle and mouse alignment feel correct
- Snap affects transform dragging
- UI print object info works
- Utility tabs are readable
- Active utility state is clear
- In-window status feedback works
- `Escape` closes the UI first while no modal or active operation is taking precedence
- Persisted state reloads after a clean restart
- `H` help prints again
- `Escape` requests exit only after the UI is closed and capture is released; dirty Scene Document or Terrain opens Save / Discard / Cancel, and `Escape` cancels that prompt
- Clean window close exits; dirty Scene Document / Terrain uses Save / Discard / Cancel
- Resize behavior remains readable
- Packaged executable launches from the root returned by `Get-HenkaPackageRoot`
- Packaged assets load without relying on the repo root
- Offline help file is included with the packaged output
- Packaged settings file is created after a clean exit
- Packaged user folder is preserved across a normal package refresh
- Packaged user folder resets only when requested explicitly

## Safe screenshots

Safe screenshots usually include only the sandbox window and its example scene.

Do not commit screenshots unless that is an intentional, reviewed part of the repo update.

## Known limitations

- OBJ loading is still early and limited to the documented subset in [docs/model-loading.md](../model-loading.md).
- Editor usability, hierarchy/project workflows, and subsystem integration remain in active development; see [current capabilities](../current-capabilities.md) and the [roadmap](../roadmap.md) for their bounded current scope.
- Production panels can detach into separate OS-level windows with close-to-redock recovery, matching controls, saved placement, and bounded title-bar drag-back recognition when a focused detached window enters the main-window envelope. Detachable Scene View remains open and requires separate manual validation if implemented later.
- Local action and viewport interaction tests now prove more basic selection and transform outcomes, but manual QA is still required for visual feel and drag comfort.
- Manual visual inspection is still the best way to confirm scene readability and interaction feel.
- A verified Windows package is suitable for local manual testing and exact
  candidate delivery; this does not constitute a public release or installer.
- The editor preferences exercised here store local key/value settings, not
  encrypted data. Saved-project progress has separate [player checkpoint](../project-player-progress.md)
  and [multi-scene route](../project-scene-routes.md) contracts.

## Manual results template

```text
Date:
Tester:
Build:

Scene visibility:
- Normal startup: centered editable Ground and default environment, with no reference or diagnostic objects:
- Optional Showcase/reference fixture (if explicitly loaded):
- Optional primitive gallery (if explicitly selected):
- Debug Grid (only when enabled or included by the selected fixture):
- Rendered ground/environment has no unexplained center crease or left/right presentation split:
- Optional Showcase Giraffe (if included by the selected reference fixture):
- Optional Showcase Rocket (if included by the selected reference fixture):
- Optional primitive-gallery Textured Cube:
- Optional primitive-gallery Material Ball:
- Optional primitive-gallery OBJ Marker:
- Optional primitive-gallery Missing Texture:
- Optional primitive-gallery Missing Model:

Controls:
- W/A/S/D:
- Q/E:
- Shift:
- Tab capture:
- Right Mouse capture:
- Mouse look:
- Pitch clamp:
- F1 wireframe:
- F2 legend:
- F3 grid:
- F4 panel:
- F5 layout:
- Scene Objects panel:
- Object Details panel:
- Object selection:
- UI grid toggle:
- UI wireframe toggle:
- UI mouse sensitivity:
- UI camera speed:
- UI reset camera:
- UI save settings:
- Editor UI Scale at 100%, 125%, 150%, and 200%; workspace independence and restart persistence:
- UI reset settings:
- UI visibility toggle:
- UI focus camera:
- UI reset transform:
- UI print object info:
- UI gizmo modes:
- UI snap toggle:
- Viewport move gizmo:
- Viewport rotate gizmo:
- Viewport scale gizmo:
- Viewport uniform scale:
- Transform snapping:
- Utility tabs:
- Active utility state:
- In-window status:
- Persisted UI state:
- H help:
- Escape behavior:
- Window close:

Resize behavior:

Notes:
```
