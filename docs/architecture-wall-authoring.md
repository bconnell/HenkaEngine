# Modular editable wall sources

`henka_authoring_mesh_create_wall` produces a native hard-surface wall
on the X/Y plane (metres), with the floor and left-end connection anchored
at 0 and the wall thickness centered on Z. A straight connected run uses
the prior segment's length as the next local X translation; for example,
three 3 m wall modules at X=0, 3 and 6 create a 9 m run. The corresponding
connection points are local (0, 0, 0) and (length, 0, 0), usable with the
ordinary object-transform grid or explicit numerical translation. This
defines a geometry convention, not a separate snapping or assembly system.

A solid wall has no opening parameters. A doorway begins at the floor,
with a positive header and side jambs. A window has positive sill and
header heights. All openings go through the entire wall thickness; the
source shares vertices and emits only outside faces around the rectangular
opening, not overlapping internal box walls. Front and back wall surfaces,
outer edges and opening reveals have independent material-region IDs.
Physical lengths and UV edge lengths agree in metres. Coplanar subdivision
edges are soft; perpendicular edges retain hard/seam intent. The constructor
returns an ordinary editable native mesh with existing HAMS persistence and
the same triangle export used by static mesh colliders. It does not silently
substitute a box collider.

Example parameters: 3 m length, 2.7 m height, 0.18 m thickness, with a
0.90×2.10 m doorway 1.05 m from the left edge; or a 1.20×1.20 m window
0.90 m from the left edge and 0.90 m above the floor. These dimensions are
editable input values, not fixed dimensions imposed by the constructor.

Use `henka_authoring_wall_requirements` to calculate exact geometric storage
or reserve additional capacity for subsequent edits. Invalid, collapsed or
unrepresentable dimensions, insufficient caller reserve and allocation
failure publish no mesh. The existing native editable-object pipeline can
consume the returned mesh; this API alone does not claim a visible editor
palette action or configurable form has been wired.
