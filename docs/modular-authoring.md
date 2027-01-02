# Modular native authoring

Henka's modular construction direction builds ordinary editable mesh sources
rather than a separate scene format or a monolithic building generator. A
module describes a physical part in metres. Its geometry, native vertex/edge/
face identities, materials and UVs remain available to the normal modeling
and asset workflows. The module's local coordinate convention makes exact
composition possible without guessing a visual placement.

## Native construction interfaces

| Module | Geometry convention and interface |
| --- | --- |
| Straight stairs | `henka_authoring_mesh_create_stairs`: closed stepped solid, centred on X/Z, floor Y=0, ascending along +Z; overall rise and run are per-step dimensions times step count. |
| Wall / opening | [Modular editable walls](architecture-wall-authoring.md): solid, doorway or window using a shared wall family; left floor anchor at the origin, length along +X, thickness centred on Z. |
| Road / curb / sidewalk | [Curbside construction](curbside-authoring.md): contiguous solid with separate material regions; modular length along +Z and ground at Y=0. |
| Profile sweep | [Authored profile sweep](authoring-mesh.md#authored-profile-sweep): a simple authored profile along an explicit open polyline, optional end caps and transported local frames. |

The [Scene Objects palette](help/sandbox3d.md#scene-objects-panel) groups the real
creation actions. Build contains Stairs and the three wall opening presets;
World contains Curbside; Forms contains Profile Sweep. The parameter draft
uses explicit metre-valued fields or editable contour/path points and Create
or Cancel. Gameplay exposes a source-less Audio Emitter with the existing
Audio inspector. These are ordinary native scene/asset actions; they do not
require an external modeling tool. Windows packaged and hardware acceptance
remain separate.

These interfaces create native editable geometry. A constructor passing its
native regression does not by itself establish a visible editor tool, complete
parameter authoring, persistence of every recipe, or packaged acceptance.
The appropriate editor path must use the same canonical scene/asset owner and
retain the native result across save, reload and subsequent editing. It must
not introduce a second scene authority or present an unavailable feature as
an enabled control.

## Composing modules

Use exact local dimensions and the existing transform/grid controls to align
adjacent independent parts. For example, three 3 m wall segments placed at
X=0, 3 and 6 form a 9 m run; a configured doorway is a real through-opening,
not a painted rectangle. The straight curbside boundary provides matching
end coordinates for successive sections. Existing scene transforms and
material regions remain independent. Automatic semantic socket snapping,
arbitrary intersections, a full architectural assembly solver, and production
visual/hardware validation are separate work, not claims of these constructors.
Example dimensions are authoring presets, not certification of building-code
compliance.

## Extension direction

Extend the same native path for architectural corners, doors, windows,
floors, railings and roofs; geometric wedges, rounded boxes, arches and bends;
environmental road sections, fences, rocks, logs and vegetation; and real
runtime-aware camera, start, volume, waypoint, sound and interaction objects.
Proposed families must not be counted as editor capabilities until the native
creation, appropriate property controls, editing and runtime acceptance are
verified. Reuse existing grid, primitive, scene and gameplay systems where
possible rather than duplicating them.
