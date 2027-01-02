# Authoring Mesh Foundation

Henka exposes a bounded polygonal authoring mesh through `<henka/authoring_mesh.h>`. This is the editor topology layer. The renderer consumes evaluated mesh data produced from this source.

> **Status:** Available within the bounded foundational Modeling scope. The mesh, topology, modeling, UV, history, persistence, evaluation, scene, renderer, bounds, and bounded collider paths share one transactional source workflow.

Stable logical component identity and reusable physical-slot storage are documented in [Stable authoring component identities](authoring-component-identities.md).

## Contents

- [Core representation](#core-representation)
- [Topology analysis and repair](#topology-analysis-and-repair)
- [Modeling operations](#modeling-operations)
- [UV operations](#uv-operations)
- [Connected Sandbox workflow](#connected-sandbox-workflow)
- [Selection and transforms](#selection-and-transforms)
- [Persistence and history](#persistence-and-history)
- [Vertex modeling](#vertex-modeling)
- [Edge modeling](#edge-modeling)
- [Loop Cut and Edge Slide](#loop-cut-and-edge-slide)
- [Loose components](#loose-components)
- [Evaluation and renderer handoff](#evaluation-and-renderer-handoff)
- [Material-region behavior](#material-region-behavior)
- [Known limits](#known-limits)

## Core representation

The current foundation provides:

- stable, non-reused logical vertex, edge, and face IDs resolved through bounded maps;
- reusable inactive physical slots;
- explicit polygon corners and edges;
- deterministic vertex-edge and edge-face adjacency;
- boundary queries;
- bounded material-region metadata;
- per-corner UV data;
- transactional face material-region editing;
- face smoothing intent;
- hard-edge intent;
- fail-closed face validation;
- non-manifold edge rejection;
- deletion safety;
- deterministic triangulation using the original fan for convex faces and ear clipping for planar concavities that reverse fan winding into caller-owned render buffers;
- evaluated normals that honor smooth-face and hard-edge intent;
- bounded shared topology undo/redo snapshots;
- versioned transactional mesh-file save/load with failed-load retention.

The API allocates only within caller-selected bounded capacities. Invalid faces and capacity failures preserve prior topology. Render buffers remain caller-owned.

An editable mesh is not permanently restricted to the capacities with which
it was created or loaded. First-party callers may use
`henka_authoring_mesh_desc_storage_bytes()` to estimate a requested reserve
and `henka_authoring_mesh_reserve()` to grow vertex, edge, face and corner
capacity transactionally. It never shrinks existing reserve. Growth preserves
logical component IDs, lineage, material slots and regions, corner UVs,
hard/seam state and exact geometric topology. An already sufficient reserve
is allocation-free. Invalid/overflowing capacity and allocation failure
retain the original mesh. A caller that intends to change topology can
reserve only the extra space it requires, then invoke the existing modeling
operation. Undo/redo checkpoints include the reserve. Existing topology
operations still reject insufficient capacity unless the caller explicitly
prepares it; the editor does not yet automatically grow every operator.


The connected face-region extrusion result can return one authoritative cap
identity per input face through `henka_authoring_mesh_extrude_face_region_with_caps()`.
Both direct editor extrusion and the modal Preview/Apply path consume those
identities instead of inferring new caps from active counts or physical slots.
The focused native regression exercises sparse/deleted face slots and cap
identity in source order for both newly created and retained caps. Native
editor graphical acceptance of the changed routes remains separate.

## Topology analysis and repair

`<henka/authoring_topology.h>` provides non-destructive analysis and explicit candidate-based repair.

### Analysis reports

Analysis covers:

- connected components;
- boundaries;
- manifold state;
- winding;
- seams;
- hard edges;
- degeneracy;
- duplicate faces;
- coincident vertices;
- valence;
- face-shape metrics.

### Repair contract

Repair is opt-in and bounded. Supported safe repairs include:

- isolated-vertex removal;
- exact duplicate-face removal when winding, UVs, material, and smoothing metadata agree;
- degenerate-face removal.

Repair builds and validates a complete candidate before source replacement. A final analysis runs before publication.

The repair path rejects:

- unsafe duplicate groups;
- non-manifold results;
- implicit vertex welding;
- implicit winding rewrites.

## Modeling operations

`<henka/authoring_modeling.h>` provides bounded constructors and transactional modeling operations.

Current operations include:

- plane creation;
- box creation;
- duplicate;
- face winding flip for one or a bounded unique face selection;
- face-normal translation for one or a bounded vertex-disjoint face selection;
- deterministic planar face triangulation for one face or a bounded batch of
  unique planar faces, including faces that share an existing edge or meet at
  a vertex;
- face extrude;
- bounded disconnected or full-edge-connected face inset;
- bounded disconnected or full-edge-connected planar face bevel rings;
- bounded face subdivision for disconnected or full-edge-connected selections;
- bounded convex planar face poke for one or a connected/disconnected selection;
- transactional deletion of one or more selected faces while preserving at
  least one renderable face;
- selected face-region extrusion with shared caps and transactional topology;
- bounded edge bevel;
- bounded loop-cut operations;
- bounded split of one selected face-backed boundary or interior edge, a
  pairwise-disjoint batch, a contiguous same-face boundary-edge chain, or a
  batch of independent boundary-edge chains at a factor in (0,1), preserving
  per-corner UVs and hard/seam metadata;
- bounded midpoint split of one selected standalone loose edge, preserving
  endpoint metadata and selecting the two replacement edges;
- bounded vertex and edge extrusion paths described below.

Each operation works on a clone and publishes only a validated result. Capacity, topology, geometry, or non-manifold rejection preserves the committed source.

Face-region extrusion accepts a deterministic set of selected faces and moves
the region along its averaged face normal. Selected adjacent faces share one
translated cap and do not receive an internal wall. An isolated region keeps
its source faces as the base; a region connected to unselected surface moves
its source face identities to the translated cap. Material regions, smoothing,
per-corner UVs, hard-edge intent, and seam intent are preserved. Duplicate,
invalid, unsupported, or failed selections leave the source unchanged. The
Sandbox editor routes the selected face region through the shared Preview,
Cancel, Apply, undo, and redo transaction, while the authoring-mesh API
remains the topology authority.

Selected-face deletion accepts a bounded unique face-ID set, validates the
complete candidate before publication, and preserves the source on invalid,
capacity-invalid, or failed requests. The shared Sandbox modeling session
routes the same transaction through Preview, Apply, Cancel, undo, and redo.

The shared Sandbox modeling session routes one or a bounded unique face
selection through the same preview, Apply, Cancel, undo, and redo boundary as
the vertex and edge extrusion paths.

Face flip preserves:

- logical face identity;
- vertex identities;
- edge identities;
- material metadata;
- smoothing metadata;
- per-corner UV correspondence.

The operation reverses only the ordered winding. Invalid or duplicate face
selections leave the committed source unchanged.

Planar face triangulation uses deterministic ear clipping and preserves each
source face identity on the first triangle, with fresh identities for the
additional triangles. The operation preserves material regions, smoothing,
and per-corner UVs. The batch form accepts unique planar faces in connected or
disconnected selections, including faces that share an existing edge or meet
at a vertex. Duplicate, non-planar, invalid, and capacity-invalid selections
fail without changing the committed source.

Native single-face, connected-region, loose-edge, compatible interior-edge
and boundary-edge/chain extrusions preserve source/cap UVs and derive new
wall charts from the authoritative source edge and measured extrusion
displacement. Skewed edges retain longitudinal and perpendicular distances.
A collapsed source edge instead produces an independent local metre-space
wall chart. Unrepresentable charts fail transactionally. This avoids zero-area
wall UVs without changing existing cap texture placement or explicit source
edge metadata. Triangle-fan mapping remains a separate authoring contract.

Face inset supports one or a bounded selection of simple planar faces. The
selection may be disconnected or may contain faces sharing exactly one
complete existing edge. Each selected face produces a deterministic inner
face and surrounding ring on one candidate mesh. Inner per-corner UVs
contract about the source chart center using the same factor as the geometry,
while ring outer corners preserve their original UVs. Affine chart density
and independent neighboring face seams remain intact instead of collapsing
the ring or stretching the inner chart. Vertex-only contact,
ambiguous multi-edge sharing, duplicate, invalid, and capacity-invalid
selections fail without changing the committed topology or selection state.

Face bevel supports one or a bounded selection of simple planar faces. The
selection may be disconnected or may contain faces sharing exactly one
complete existing edge. Each selected face produces a deterministic planar
bevel ring on one candidate mesh using the same corrected inset chart mapping,
and Apply selects the resulting bevel faces
in Face mode. Vertex-only contact, ambiguous multi-edge sharing, duplicate,
invalid, and capacity-invalid selections fail without changing the committed
topology or selection state.

Face subdivision supports one or a bounded selection of simple planar faces.
Disconnected faces and faces sharing complete existing edges are applied through
one candidate-first transaction. Each selected face produces a center vertex,
edge midpoints, and a quad fan; a midpoint on a shared edge is reused while
per-face corner UVs and material/smoothing metadata remain authored on the
resulting faces. Apply selects the resulting center vertices in Vertex mode.
Vertex-only contact, duplicate, invalid, and capacity-invalid selections fail
without changing the committed topology or selection state.

Face poke supports one or a bounded selection of simple convex planar polygons.
Selected polygons may be disconnected or may share complete existing edges. The
operation adds one center vertex for each selected face and replaces each
polygon with a triangle fan on one candidate mesh while preserving the source
face identity, material region, smoothing, and per-corner UV data. Apply selects
the resulting center vertices in input selection order in Vertex mode.
Duplicate, vertex-only shared contact, non-planar, concave, self-intersecting,
degenerate, invalid, and capacity-invalid selections fail without changing the
committed topology or selection state.

## UV operations

`<henka/authoring_uv.h>` currently provides:

- per-face planar projection on each principal axis;
- bounded per-face UV transforms;
- single-face packing helpers;
- bounded scaling and packing of the complete UV island containing a selected face;
- deterministic bounded packing of every UV island into the unit square;

Packing uses local chart coordinates and widened intermediates rather than cancellation-prone global scale/offset arithmetic. Native regression cases cover translated and extreme finite charts, requested padding and aspect ratio, and reject a result that collapses previously distinct corners at storage precision without changing the source mesh.
- deterministic planar-chart unwrap for connected planar UV islands;
- deterministic spherical unwrap for bounded ellipsoidal or spherical surfaces
  around the selected X, Y, or Z axis, with centered pole UVs and generated
  longitude-wrap seams;
- finite-value validation;
- seam detection from shared topology and explicit edge seam metadata.

The shared Sandbox modeling session routes one selected face through
transactional UV projection, uniform scaling, and padded unit-square packing.
The island operations affect faces connected through non-seam edges while
preserving existing UV seams as boundaries. The all-islands operation uses a
deterministic bounded grid and preserves each island's relative UV proportions.
Each operation supports preview, Apply, Cancel, and the existing authoring
undo/redo history; UV state persists through the HAMS source path.

In Edge mode, the Sandbox exposes a transactional Toggle UV Seam operation for
the selected edges. It supports preview, Cancel, Apply, and authoring undo/redo;
the explicit seam state is persisted through HAMS v8. The Sandbox Face-mode
panel also provides transactional planar-chart unwrap. It projects each
seam-delimited planar island on its dominant geometric axis and packs the charts
into a padded unit-square grid. Degenerate or non-planar islands are rejected
without changing the source. Spherical unwrap maps normalized longitude and
  latitude for bounded non-degenerate ellipsoidal or spherical surfaces, uses a
  stable centered U value at poles, and marks the generated longitude boundary as
  a seam. Other automatic unwrap strategies remain outside this bounded scope.

## Connected Sandbox workflow

The mesh, modeling, UV, history, evaluation, and file APIs share one bounded representation.

The Sandbox exercises the first horizontal editor connection through the selected Textured Cube and Add Cube results. Each object owns:

- a bounded authoring box;
- independent history;
- evaluated renderer data;
- local bounds;
- object-specific authoring state.

The viewport ray picker resolves hits to authored component identities.

Imported entities are not automatically authoring-enabled. Make Editable welds exactly coincident render vertices; distinct nearby source positions remain distinct. Use an explicit distance-weld edit if merging nearby positions is intended. A triangle-only import retains its triangle faces; the generic primitive bridge never guesses polygon grouping from adjacent draw triangles.

The opt-in native OBJ file API (`sandbox3d_authoring_object_create_from_obj`) and model-data bridge can use loader-recorded sparse polygon spans from `henka_model_data_load_obj_with_provenance`. For strictly convex planar source polygons whose actual validated triangulation matches a winding-preserving boundary fan, the bridge creates one editable polygon, rotates the boundary anchor to preserve the original renderer triangles and UV interpolation, and sizes corner capacity from source data. Concave, nonplanar, collinear-boundary or otherwise incompatible n-gons remain exactly the renderer's validated triangles; the provenance result counts these and native import logs the fallback. Independent OBJ triangle records are not merged. Renderer-only OBJ loading remains unchanged without provenance allocation. Existing coincident-position weld and imported-normal/material bridge policies remain unchanged. Sandbox Make Editable also recognizes an ordinary OBJ mesh source in a bound Game Authoring Scene Document when its live mesh matches the loaded non-fallback asset identity. The action resolves the file against the engine asset base using confined regular-file validation, not a user-selected arbitrary path. The native owner uses the same editable mesh, selection and undo controls; its Save/Save As transaction requires the explicit previous asset identity and matching replacement render, retains the original OBJ file, and publishes a separate native HAMS generation. Prefab/glTF scene sources are not implicitly detached; render-only ordinary OBJ assets do not acquire editor physics proxies. General OBJ asset insertion from the UI remains separate.

The current Sandbox bridge clones validated authoring sources into independent per-entity authoring state. Duplicating an authored object produces an independent editable source. Selecting another entity activates that entity's wrapper.

For objects using the Sandbox box-collider contract, a duplicate receives a separate bounded collider. The duplicate collider is retired with its object. The source body remains owned by its original descriptor.

## Selection and transforms

Object Details Authoring exposes bounded Vertex, Edge, and Face modes.

### Selection behavior

- `Ctrl`-click adds components to the active mode.
- Scene View drag performs bounded box selection against projected source components.
- Replace, Ctrl-add, and Shift-subtract operations commit atomically.
- Normal mode accepts front-facing components proven frontmost by a source-mesh ray and excludes components behind unrelated opaque, depth-tested rendered meshes. Hidden objects, internal helpers and the editor floor do not block; transparent, masked and transmissive mesh surfaces are nonblocking.
- X-Ray keeps the front-facing policy and permits selection through occluding mesh surfaces.
- Renderer triangulation never appears as authored edges.
- The Scene View reports the active topology mode and selected-component count.
- Select All, Select None, Invert, and Shrink use deterministic sorted component IDs.
- Failed replacement allocation preserves the prior selection.

Current selected-component visualization uses:

- amber crosses for vertices;
- cyan segments with endpoint markers for edges;
- orange borders with center markers for faces;
- a stronger mode-specific marker for the active edit target.

### Translation and shaping

The Sandbox exposes bounded Move X+, Move Y+, and Move Z+ operations through cloned-mesh publication.

Face mode also provides Normal + and Normal -. These operations move the active face's shared vertices along its evaluated local-space normal through the same transactional source, render, bounds, and collider path.

Malformed or degenerate faces and distances outside the bounded editor range are rejected.

### Selection growth

Face mode provides:

- Grow Selection for one topology-adjacent ring;
- Select Connected for the complete reachable component within the bounded selection budget.

### Pivot and orientation policy

Rotate Selected and Scale Selected expose:

- median pivot;
- active-component pivot;
- per-face individual pivot;
- world orientation;
- local orientation;
- face-normal orientation for rotation.

The viewport Move, Rotate and Scale gizmos act on the selected source components, using the active orientation and pivot rather than changing the scene entity transform. G/R/S start the same component transform workflow; X/Y/Z constrain an axis, numeric Move accepts distance, Rotate accepts degrees, and Scale accepts a multiplier. Confirm once to add one history entry, or Escape to restore the source. A zero-motion confirmation leaves history unchanged. Shared vertices cannot receive conflicting individual-face transforms; ambiguous selections are rejected. Rendering, bounds and supported collider updates remain transactional.

### Soft movement

Soft Move X+, Soft Move Y+, and Soft Move Z+ use a bounded one-ring linear falloff:

- selected vertices receive full translation;
- directly adjacent vertices receive half translation.

This is a generic authoring operation and an early shaping foundation.

## Persistence and history

Face mode exposes:

- material-region editing;
- Flip;
- Extrude;
- Inset;
- Bevel;
- Subdivide;
- Poke Face(s);
- Project UV;
- Pack UV;
- Undo;
- Redo;
- Save Project;
- Reload Project.

Every successful edit follows the same publication sequence:

1. Build a candidate source.
2. Validate the candidate.
3. Evaluate renderer geometry.
4. Create a normal renderer mesh.
5. Update scene-entity mesh and local bounds.
6. Update the bound box collider when present.
7. Checkpoint history.

Any evaluation, renderer, scene, bounds, history, or file-parse failure preserves the prior source, renderer mesh, bounds, and linked collider state.

### Per-object authoring persistence

Save Project publishes a new immutable HAMS generation first, then atomically replaces the version 3 manifest. The supplied source path is a generation prefix; the manifest and authoring object expose the actual committed source path. A failed publication leaves the prior manifest and its source untouched. Previous generations are retained because another manifest may still reference them; no automatic generation pruning is performed. Standalone Save Source remains a separate explicit export. The manifest stores:

- source path;
- transform;
- visibility;
- modifier recipe, committed paint tile and, when provided by the editor, native material settings and showcase provenance.

Version 1/2 manifests and their legacy material sidecars remain readable. Version 3 does not use an old sidecar. This is a process-level atomic publication boundary, not a guarantee against every filesystem or host power-loss failure.

Save/reload controls use a confined engine-owned user-data slot derived from the selected entity identity. Selecting or duplicating one authored object cannot overwrite another object's authoring source.

This persistence currently operates per authored object. Complete scene/project serialization remains unfinished.

### Selection history

The authoring bridge stores one bounded selected-face identity beside each mesh-history snapshot. Face-backed and loose-edge splits additionally store their component-mode selection snapshots so the original edge and the two replacement edges return through undo/redo.

- topology operations select their deterministic result;
- undo/redo restores the matching prior or next face when it still exists;
- a new edit after undo truncates topology and selection history together;
- Reload resets selection history to the validated replacement source.

A missing or malformed project manifest, source, or transform preserves the current scene mesh, bounds, transform, visibility, and authoring history.

When the bounded authoring wrapper closes, it restores the mesh and local bounds owned by the entity before authoring took ownership when no other editor path has replaced the active evaluated mesh.

Scene selection remains the generation-checked scene-entity authority.

## Vertex modeling

### Merge

Vertex merge is available through:

- `henka_authoring_mesh_merge_vertices`;
- `henka_authoring_mesh_merge_vertices_by_distance`.

Center and active-vertex modes use deterministic stable-ID selection, preserve per-face corner UVs and face metadata, reconcile active endpoint-pair edges, and never reuse retired logical IDs.

Distance merge uses:

- a finite positive tolerance;
- deterministic stable-ID union-find clustering;
- a bounded spatial hash;
- double-precision cluster means.

A no-op distance merge returns success without changing topology or history. The Sandbox stores merge distance as transient per-object UI state. It is not serialized into HAMS or project manifests.

### Dissolve, delete, and connect

Bounded core and Sandbox Vertex Modeling paths provide:

- vertex dissolve;
- vertex delete;
- vertex connect.

Dissolve supports boundary corner removal and unambiguous manifold triangle fans. Fan dissolution rejects ambiguous, non-triangle, and non-manifold cases, radial hard edges or explicitly marked UV seams, and discontinuous UVs at the center or retained corners. Rejection leaves the source and its chart boundaries unchanged.

Delete removes selected vertices and their incident faces, then removes only newly orphaned vertices in the affected neighborhood.

Connect splits one face between two non-adjacent corners. The original face ID is preserved. The new face receives a fresh logical ID in a reusable physical slot. The shared Sandbox modeling-operator session exposes this bounded vertex selection through Preview, Cancel, Apply, and the existing undo/redo boundary without publishing the preview into the committed source.

### Rip face corners

`henka_authoring_mesh_rip_vertex_face` separates exactly one incident face
corner from a selected surface vertex. The operation duplicates the selected
vertex, reassigns the lowest logical-ID incident face to the duplicate, and
leaves the original vertex on the remaining faces. Vertex position, UV,
material, face smoothing, per-corner UVs, and the exposed hard/seam edge intent
are preserved. The candidate is validated before publication, so invalid,
loose, unsupported, or capacity-invalid requests leave the committed mesh
unchanged.

The Sandbox exposes this bounded operation as `Rip Face(s)` in Vertex mode. It
accepts one or more selected surface vertices when the lowest logical incident
face chosen for each vertex is pairwise vertex-disjoint. The shared
Preview/Cancel/Apply, selection, undo, and redo boundary is used for the whole
selection, and Apply selects all new duplicate vertices. The core API also
accepts explicit vertex/face pairs for callers that need deterministic face
selection. Overlapping or otherwise generalized seam-rip workflows remain
outside this bounded operation.

### Smooth Vertices / Relax

`henka_authoring_mesh_smooth_vertices` moves selected connected vertices toward
the simultaneous average of their current topological neighbors. The factor is
finite and bounded to `[0,1]`; factor `0` is an intentional no-op and factor
`1` reaches the neighbor average.

The operation evaluates every target from the unchanged source before changing
any position, then validates and publishes one candidate. It preserves stable
component identities, topology, per-corner UVs, material regions, smoothing,
and hard-edge/seam metadata. Duplicate or invalid selections and loose
vertices without incident edges fail closed without partial publication. The
Sandbox exposes the same operation through Vertex mode with Preview, Cancel,
Apply, and the existing direct-object undo/redo boundary.

### Vertex Extrude

Bounded Vertex Extrude supports a connected open boundary vertex fan, including the one-face corner case, a compatible closed interior fan, and a batch of compatible closed interior fans. The batch includes connected selected interior vertex regions whose incident face neighborhoods overlap.

The operation:

- creates one offset cap vertex;
- replaces the incident fan;
- creates two boundary side faces;
- preserves per-face material and smoothing metadata for a closed-fan offset cap;
- publishes through the shared source/render/bounds/collider/undo transaction.

It rejects disconnected, loose-edge, and incompatible-normal fans.

Batch Vertex Extrude also supports pairwise fan-disjoint compatible closed
interior vertices and connected compatible interior vertex regions. Each
selected fan is evaluated on one candidate; the original selected vertices
remain valid loose vertices and each replacement cap preserves its source face
material, smoothing, and corner UV state. Duplicate selections, unsupported
mixed or non-manifold neighborhoods, open or loose vertices, and capacity
exhaustion fail without changing the committed source. The Sandbox
routes the batch through Preview, Cancel, Apply, and the existing Undo/Redo
history boundary.

### Vertex Bevel

Vertex Bevel is an atomic multi-selection operation. It uses a deterministic edge/end-point cut table and:

- rejects non-finite values;
- rejects zero and overlapping requests;
- rejects non-manifold input;
- rejects capacity-invalid requests;
- preserves per-corner UV interpolation;
- preserves original hard trimmed segments;
- creates same-material interior caps with deterministic planar UVs;
- leaves normal boundary vertices open.

Successful Sandbox bevels replace Vertex selection with live cut vertices and use the standard history/render/bounds/collider transaction. The modeling operator routes Vertex Bevel through Preview, Cancel, Apply, Undo, and Redo while restoring the live cut-vertex selection with the corresponding topology state.

## Edge modeling

### Dissolve and delete

Transactional dissolve is available for one compatible interior edge or a
bounded pairwise-disjoint selection of compatible interior edges. Selected
edges may not share endpoints or incident faces; hard, seamed, metadata-
discontinuous, and otherwise incompatible selections fail closed.

Transactional edge delete supports one face-backed edge, removing its incident
face set while preserving vertices, or a bounded pairwise-disjoint selection of
face-backed edges with disjoint endpoints and incident faces. Standalone wire
edges also support a bounded pairwise-disjoint batch that removes only those
edges while preserving their vertices. Mixed domains, overlapping face sets,
duplicate edges, and shared endpoints fail closed.

### Interior Triangle Edge Flip

The authoring mesh can replace one compatible interior diagonal shared by two
triangles with the opposite diagonal through a candidate-first transaction. The
operation preserves the two face identities, material-region and smoothing
metadata, per-corner UV data, and validated winding. Boundary edges, hard or
seamed edges, UV-discontinuous pairs, non-triangle faces,
metadata-discontinuous pairs, an existing opposite diagonal, and
capacity-invalid or otherwise ambiguous requests fail without publishing a
partial mesh.

The Sandbox routes this operation through the shared Edge-mode
Preview/Cancel/Apply session and the direct authoring-object path. Apply
selects the replacement edge, and both routes use the existing authoring
Undo/Redo history boundary.

### Edge Bevel

Bounded edge bevel currently supports:

- one boundary edge whose endpoints belong to one face;
- a pairwise vertex-disjoint selection of boundary edges on distinct faces;
- same-face boundary batches with shared-endpoint corner caps;
- one compatible interior edge in an isolated two-quad patch;
- pairwise vertex-disjoint interior edges across isolated patches; and
- a bounded connected quad-strip selection with disjoint edge endpoints;
- one compatible three-edge branching interior fan around a valence-three
  vertex, with a generated center cap.

These forms share one selected-edge bevel contract and create interpolated cut vertices and quad bevel faces transactionally. The singular API remains as a compatibility wrapper.

Interior bevel rejects:

- hard edges;
- material discontinuities;
- smoothing discontinuities;
- UV discontinuities;
- non-quad faces;
- neighboring shared boundaries;
- ambiguous endpoint fans.

Boundary batch bevel rejects shared faces and unsupported endpoint sharing.
The branching interior form is limited to three compatible non-hard edges in
three matching quad faces around one valence-three vertex. It creates one
center cap and publishes only after the updated faces, bevel quads, cap,
metadata, UVs, and geometry validate together. Mixed selections, larger or
ambiguous branching domains, and broader interior edge-set bevel remain
incomplete.

### Surface-connected Edge Extrude

The core API supports bounded surface-connected extrusion for one open boundary edge, a contiguous boundary-edge chain, a batch of independent boundary-edge chains, a pairwise vertex-disjoint batch on distinct faces, one compatible interior edge shared by two quads, a pairwise-disjoint batch of compatible interior edges, a simple connected interior-edge path across compatible quad strips, a batch of independent simple connected interior-edge paths, one compatible closed interior edge cycle that exactly bounds one source face, one compatible connected closed interior edge cycle that encloses a unique smaller connected face region, and one compatible complete closed interior edge fan around an interior vertex.

The operation:

- offsets the edge along its incident face normal;
- replaces that edge in the source face;
- creates one connecting quad per selected edge;
- preserves selected hard-edge intent;
- publishes after topology and geometry validation.

Boundary chains are partitioned by endpoint connectivity. Each connected
component must belong to one boundary face and be an open chain or a simple
closed loop; independent components are applied together through one
candidate-first transaction and may belong to different faces.

For the compatible interior cases, the lower logical-ID incident quad is selected deterministically for each edge. That quad replaces the shared edge with an offset edge and receives one connecting quad; the neighboring quad remains unchanged. The source faces must be quads with matching material and smoothing metadata, and the source edges must not be hard or seamed. Per-corner UVs and face metadata are preserved on the selected quads and connecting quads. Pairwise-disjoint selections and independent simple paths publish all transactions through one candidate-first commit. Each connected path must be simple, pairwise vertex-disjoint, and have exactly two path endpoints. A closed cycle is accepted when every selected edge is a compatible two-face edge, the cycle is one connected degree-two loop, and it either bounds one source face or separates a unique smaller connected face region; the accepted region uses the canonical face extrusion transaction. A complete closed interior edge fan is accepted when every selected edge shares one interior vertex, all of that vertex's incident edges are selected, and the selected edges bound one compatible quad face fan; it uses the same canonical face-region transaction. Equal-sized, non-separating, incomplete, overlapping, or otherwise ambiguous cycles and fans are rejected as unsupported.

Other interior/manifold configurations, mixed metadata, non-quad faces, mixed/shared-endpoint selections, cyclic domains outside the documented single-face-bounded or uniquely enclosed form, larger branching, and otherwise unsupported batches remain unsupported. Disconnected selections are supported as independent compatible edges and simple connected paths; broader disconnected interior components remain unsupported.

The shared Sandbox modeling session exposes this path through Preview, Cancel,
and Apply for one edge, a contiguous chain, a compatible closed interior edge
cycle, a compatible closed cycle enclosing a unique smaller connected face
region, a complete closed interior edge fan, a bounded batch of independent boundary chains, or a compatible
interior path. The Authoring panel uses the
shared amount control, and applied edits use the existing Undo/Redo history
boundary.

### Boundary Edge Bridge

Edge mode can bridge either two distinct compatible boundary edges, two
disjoint equal-length compatible boundary-edge chains, or a bounded even
selection of independent compatible chain pairs. Both chains in each pair must
be open or both must be simple closed loops. The operation creates one
transactional quad per paired edge, uses deterministic endpoint pairing for
open chains or cyclic offset/direction pairing for closed loops, and preserves
source material, smoothing, and endpoint UV data. The Sandbox modeling session
exposes the operation through the Edge-mode
Preview/Apply/Cancel path and the authoritative source/render/history
transaction, with Undo and Redo for the applied edit.

### Exact Coincident Interface Stitch (native mesh API)

Two already-open, explicitly matched boundary loops within one mesh can be
stitched on an axis-aligned common plane. The loops must contain distinct
paired vertex IDs at exactly equal positions, with opposite incident winding
and geometry on opposite half-spaces. The first interface retains its vertex
identities; the original face loops, corner UVs, smoothing, material regions
and mapped hard/seam edge attributes are retained. No joining quads are inserted
between coincident edges. The operation rejects unmatched vertices, crossing
faces, overlapping same-side inputs and closed caps before publication, and
allocation failure leaves the source unchanged. Native tests verify a welded
closed quad result and exact HAMS cold readback. This is an underlying mesh
operation, not yet a cross-object or arbitrary-intersection join, closed-cap
removal, interface snapping workflow, or non-destructive editor modifier.

### Exact Planar Closed Module Join (native evaluation API)

Two closed single-component meshes can be evaluated in a common first-local
coordinate frame when an explicitly translated second module has the exact
opposing planar cap boundary. The axis and plane, translation, and any
second-operand material-region remapping are explicit. The evaluator removes
both internal cap sets and stitches the matching exterior boundary without
adding coincident faces. First-operand surviving IDs remain stable; the
second operand receives new IDs in the result, with its corner UVs and
material identities remapped. Source operands remain unchanged; the same
validated candidate can be copied for permanent mesh publication or used by
an eventual non-destructive assembly owner. Native wall and curbside fixtures
verify closed exterior topology, per-face metadata, material remapping,
allocation rollback, HAMS readback and mesh-history undo/redo. Translation
must be exactly representable; arbitrary rotations, scaling, approximate
booleans and inferred matches are not provided by this operation. Scene entity
ownership/retirement, parented assemblies, manual editor joining and persisted
non-destructive recipes remain separate integration work.

### Boundary Loop Fill

Edge mode can fill one or more independent selected closed boundary edge loops
in one candidate-first transaction. Each selected edge must be a unique
face-backed boundary edge. The selected edges are partitioned into simple
closed cycles; shared-vertex, branched, mixed, duplicate, invalid, and
capacity-insufficient selections fail without publishing a partial result.
New faces inherit the source boundary metadata, and the Sandbox operator
selects all newly filled faces after Apply. Preview, Cancel, Apply, Undo, and
Redo use the shared authoring-object source/render/bounds/physics/history
boundary.

## Loop Cut and Edge Slide

### Single-quad Loop Cut

A bounded single-quad face loop cut:

- interpolates two opposite boundary edges;
- creates two quad faces;
- rejects shared-boundary faces that would create a T-junction in neighboring topology.

### Quad-strip traversal

The shared topology layer provides deterministic compatible quad-strip traversal for modeling operators. It records ordered face, entry-edge, and exit-edge identities.

Traversal can terminate at an open boundary or report a closed ring. It rejects:

- hard crossings;
- material discontinuities;
- smoothing discontinuities;
- UV discontinuities;
- non-quad crossings;
- non-manifold crossings;
- ambiguous crossings.

No partial traversal result is published.

The same topology layer orders connected selected edge chains and cycles deterministically for Edge Slide.

### Isolated multi-face Loop Cut

For the isolated quad multi-cut editor operation, the private preview/commit candidate now reserves its checked vertex, edge and face growth before invoking the existing bounded core operator. The authored source is untouched until publication; preview cancellation, allocation failure, and undo/redo preserve the existing ownership and identity contracts. Automatic capacity growth for other operators is not established by this change. Native object-authoring regressions pass; visible operator and exact Windows acceptance remain open.

The core modeling API and Sandbox authoring path support a bounded batch Loop
Cut for a selected set of vertex-disjoint isolated quad faces. Each source
face keeps its identity and receives one fresh second-face identity at the
same validated edge factor. The operation is candidate-first and preserves
material, smoothing, and per-corner UV data through the normal source/render,
bounds, physics, and history transaction.

Duplicate faces, shared vertices, non-isolated faces, non-quad faces, invalid
factors, and insufficient capacity fail without publishing any part of the
batch. Preview, Apply, Cancel, Undo, and Redo use the same authoring-object
transaction boundary as the existing single-face and quad-strip operations.
When more than one face is selected in the Sandbox Authoring panel, the
factor-controlled Loop Cut control routes this bounded isolated-face batch
operation before attempting any connected quad-strip route.

### Factor-controlled and uniformly spaced Loop Cut

The editor Loop Cut operator accepts a validated user-entered factor and supports compatible open strips and closed rings.

The workflow provides:

- Preview/Refresh;
- Apply;
- Cancel.

Preview changes evaluated render state only. Apply publishes the complete candidate through the transactional authoring path.

The core API provides a bounded uniformly spaced multi-cut variant across a
compatible open quad strip or closed quad ring. The Sandbox authoring path can
choose the longest compatible strip from the selected quad, then routes the
candidate through Preview, Apply, Cancel, and the existing undo/redo history.
It creates quad faces only and preserves the source material, smoothing, and
per-corner UV state.

The core API and Sandbox authoring path also support a bounded batch of
compatible quad strips. Multi-face selection supplies one deterministic strip
start per selected quad. Connected strips may share vertices, and compatible
strips may intersect through shared quad faces. The batch is executed in
stable start-edge-ID order on one candidate mesh, so input/selection ordering
does not change the resulting topology. Each later strip is re-walked against
the already-updated candidate. If a prior cut consumes a later start edge or
leaves a non-quad or otherwise ambiguous traversal, the complete batch fails
without publishing partial topology. Preview, Apply, Cancel, Undo, and Redo
use the same transaction boundary as the single-strip workflow.

General branching networks, duplicate traversals from opposite strip ends,
networks whose canonical execution consumes a later strip seed, and other
ambiguous loop-cut domains remain unsupported. Generalized split workflows
beyond the bounded face-backed boundary/interior batch and standalone
loose-edge operations also remain unfinished.

### Edge Slide

Edge mode provides signed-factor Edge Slide for one or more pairwise
vertex-disjoint compatible open edge-loops or closed edge-cycles selected in
one transaction.

The modeling session supports:

- numeric factors in `(-1, 1)`;
- Preview;
- Cancel;
- one transactional Apply for the complete selection.

The operation moves every selected loop toward its deterministic adjacent side
while preserving topology and uses the shared source/render/bounds/collider/
undo publication path. Mixed, overlapping, boundary, hard/seamed, or
metadata-incompatible loop selections fail without publishing a partial move.

### Cylindrical UV unwrap

The core authoring-mesh API and Sandbox Authoring panel provide a bounded
cylindrical unwrap around the selected X, Y, or Z axis. The operation maps the
angular coordinate to U, the axial coordinate to V, applies the requested
unit-square padding, and marks the generated angular wrap boundary as a UV
seam. It is intended for non-degenerate cylindrical side surfaces; input with
no axial span or a vertex on the selected axis is rejected without changing
the committed mesh.

The operation is candidate-first and preserves topology, material regions,
smoothing, and existing seam state outside the generated wrap boundary. The
Sandbox routes it through Preview, Apply, Cancel, Undo, and Redo alongside the
existing planar and island UV operations.

## Loose components

The authoring representation supports explicit loose vertices and standalone wire edges with:

- stable logical IDs;
- bounded physical storage;
- deterministic endpoint ordering;
- HAMS v8 transactional persistence with explicit seam metadata.

A standalone edge connects two distinct active vertices. It has zero incident faces until a face consumes that endpoint pair. It can be removed explicitly while face-less.

### Loose-vertex Extrude

The core modeling API supports bounded explicit-direction loose-vertex extrusion.

It:

- preserves the source vertex;
- inherits UV/material metadata;
- creates one standalone wire edge to the new vertex.

It rejects zero directions, zero distances, connected vertices, invalid geometry, and capacity exhaustion.

### Loose-edge Extrude

The core modeling API supports bounded explicit-direction loose-edge extrusion for
one or a pairwise-disjoint batch of standalone wire edges.

It:

- creates one parallel edge and one quad face per selected source edge;
- inherits endpoint UV/material metadata;
- preserves source-edge hard intent.

The complete selection is evaluated against the original mesh and published as
one validated candidate. The Sandbox Edge-mode operator routes the operation
through Preview, Apply, Cancel, Undo, and Redo.

It rejects face-backed edges, mismatched endpoint materials, degenerate offsets, and capacity exhaustion.

### Loose-edge Split

The core modeling API and Sandbox Edge-mode path support splitting one selected
standalone wire edge, or a bounded pairwise-disjoint batch of standalone wire
edges, at each midpoint. Each new vertex interpolates endpoint UVs and inherits
the endpoint material region. Each pair of replacement edges preserves the
source hard-edge and seam intent. The operation rejects face-backed edges,
mismatched endpoint materials, shared endpoints, duplicate selections,
degenerate source edges, and capacity exhaustion without publishing a partial
mesh. The Sandbox selects all replacement edges and restores the prior edge
selection through undo/redo.

### Loose-edge Delete

The core modeling API, object-authoring route, and shared modeling operator
support deleting one or a bounded pairwise-disjoint selection of standalone wire
edges. The operation preserves every loose-edge vertex and its remaining
metadata, rejects face-backed, duplicate, shared-endpoint, invalid, or
capacity-exhausting selections, and publishes the candidate only after the full
deletion set validates. Preview, Apply, Cancel, undo, and redo use the same
source/render/history transaction as the existing face-backed edge delete path.

### Face-backed Edge Split

The core modeling API supports splitting one selected face-backed boundary or
interior edge at a factor strictly between zero and one, a bounded batch of
pairwise-disjoint face-backed edges, one contiguous same-face boundary chain,
or a bounded batch of independent boundary chains. The new vertex interpolates position and
per-corner UV state. Each incident face receives the new corner, and the two
replacement edges preserve the source hard-edge and seam intent. Boundary and
two-face interior edges are supported; non-manifold edges, incompatible
endpoint material regions, invalid factors, overlapping or duplicate batch
selections, and capacity exhaustion fail closed without publishing a partial
mesh.

The Sandbox Edge-mode operator exposes the same operation through Preview,
Apply, Cancel, and undo/redo. Preview leaves the committed source unchanged;
Apply selects the two replacement edges for each split. A selected contiguous
boundary chain may share endpoints when all edges belong to one source face;
independent boundary chains may be selected together when their components do
not share endpoints and each component belongs to one source face. Mixed-face
chains, branched components, duplicate edges, and ambiguous shared-endpoint
components are rejected. The existing pairwise-disjoint boundary or interior
batch path remains available for selections outside this boundary-chain form.

### Sandbox loose-component session

The shared Sandbox modeling-operator session previews, cancels, and applies
extrusion for exactly one selected face, loose vertex, or standalone edge.
The Authoring panel exposes the same bounded Preview/Apply/Cancel path with a
face-normal amount for faces or a numeric Y-axis amount for loose components.

Dedicated broader loose-component creation and generalized extrusion workflows remain unfinished.

## Evaluation and renderer handoff

The authoring mesh is the committed topology source. Evaluation produces renderer-consumable primitive data.

Current evaluation supports:

- face-backed triangle output;
- homogeneous wire-only output as bounded lines;
- isolated-vertex-only output as bounded points;
- mixed surface-plus-loose output as a bounded composite mesh with triangle, line, and point parts.

The Sandbox topology overlay presents committed source vertices and wire edges for inspection and selection and gives loose components a distinct visual treatment.

### Public authoring-to-render API

Client applications can call `henka_mesh_create_from_authoring_mesh` from `<henka/mesh.h>`.

The contract requires:

- caller-owned authoring source;
- an empty output slot at entry;
- bounded and checked counts and indices;
- an empty output slot after allocation or evaluation failure.

The renderer owns the resulting mesh resource. The function does not create material authority. glTF scene/material ownership remains in the existing asset path.

### Native indexed triangle geometry

`henka_authoring_mesh_export_triangle_geometry` exports face-backed positions and indices in the same deterministic face tessellation used by render evaluation. It preserves source vertex identity across adjacent faces, including shared edges, and does not merge distinct source vertices at coincident positions. Loose points and edges are excluded. UV and normal splits used for rendering do not become topology seams in this geometry view.

The caller provides a zero-initialized `henka_authoring_triangle_geometry`. Successful export owns both arrays; `henka_authoring_triangle_geometry_destroy` releases them and resets the result. Invalid input, size overflow, and allocation or tessellation failure leave an empty output unchanged. This is a source geometry API, not automatic collision or a replacement for physical shape validation.

### Bounds

`henka_authoring_mesh_get_bounds` computes bounds from active source vertices. Consuming scenes can publish local bounds from the same geometry source.

### Tangents

The evaluator tangent field is transport metadata for the bounded authoring representation. The renderer derives and orthogonalizes a stable tangent at the authoring-to-render boundary when the basis is not authoritative.

This keeps shading basis generation in the shared renderer path while preserving authored topology and UV ownership.

## HAMS file format

`henka_authoring_mesh_save_file` writes HAMS v8 using explicit little-endian 32-bit integers and IEEE-754 float bit patterns.

Each save:

1. writes to a unique same-directory temporary path;
2. flushes the complete candidate;
3. atomically replaces the destination only after successful completion.

A failed or concurrent save preserves the prior valid source.

HAMS and OBJ saves create their same-directory temporary files exclusively.
A collision is rejected without opening or removing the existing file.
Both exporters consume their owned stream even after a failed write or
flush; only successful write, flush and close permit atomic replacement.
HAMS loading checks stream closure before swapping the validated candidate
into the live mesh. The HAMS v8 and OBJ formats are unchanged.

Focused output-finalization regression: exact helper blob
`0922d6a3ad69e2d3e526a98fa0ff586b4dfb9b9f` and test blob
`c51b6e2e6b4a6b6ddf34a966bb28ae19455a77b6` passed GCC C17 strict
conversion/shadow warnings, optimized NDEBUG execution and AddressSanitizer
and UndefinedBehaviorSanitizer. The regression exercises all eight
write/flush/close result combinations 10,000 times through service doubles,
plus null-stream rejection and successful real stdio finalization. It is
registered with CTest. Full native HAMS/OBJ export, collision ownership,
load publication and Windows acceptance remain pending; no hosted CI
requested. The consolidated successor also flushes after a failed write,
then closes unconditionally; the revised helper and regression require fresh
native acceptance.

HAMS v5 is the first version whose validity contract includes loose vertices and zero-face wire edges.

HAMS v6 retains that loose-topology contract and adds one explicit seam byte to
each modern active-edge record. HAMS v7 retains the v6 record layout and
supports configured face-corner capacities above the former 32-corner limit,
up to the hard vertex bound. The seam state is independent of hard-edge intent
and is used as an island boundary by UV authoring and topology analysis. HAMS
v8 retains the v7 capacity and seam behavior and adds the material-slot table
and stable region-to-slot assignments. Region identities remain separate from
material identities.

### OBJ source export

`henka_authoring_mesh_save_obj` writes authored surface geometry and face-corner
UVs through an atomic temporary-file replacement. Standalone face-less edges
are emitted as OBJ `l` line records. Stable Henka IDs, material regions,
hard-edge flags, seam flags, smoothing metadata, and loose vertices without an
edge remain HAMS-only state. The Sandbox Object Details panel exposes separate
Export HAMS and Export OBJ actions; OBJ export does not change the canonical
HAMS source path.

The loader accepts:

- current HAMS v8;
- HAMS v7, with material regions migrated to the implicit default slot;
- HAMS v6, including loose topology and explicit seam state;
- loose-topology HAMS v5, with explicit seam state defaulting to false;
- repository-supported surface-only HAMS v2;
- surface-only HAMS v3;
- surface-only HAMS v4.

A legacy v4 file containing a loose edge is rejected. Legacy files are validated and migrated in memory only. Automatic rewriting is not performed.

`henka_authoring_mesh_load_file_new` reads bounded capacities from the file header, validates them, creates the candidate, and leaves the output slot empty on failure.

## Material-region behavior

Material regions are stable authored surface identities, separate from material identity. Each authoring mesh owns a material-slot table; region-to-slot bindings refer to relative material asset paths, while unbound regions use the implicit default slot. Runtime materialization resolves those paths through the asset manager and derives deterministic renderer draw sections from the mesh bindings. A missing non-default material fails materialization without erasing the saved region or binding. Native project scene and editable asset reopen hydrate referenced file-backed `.material` definitions from the explicit project root before render construction. Legacy object Reload Project and startup restore also supply the engine user-data material root before replacing the authored source; existing manifest source-path semantics are unchanged. A warm definition is reused only through the existing canonical loader identity check; missing or conflicting sources fail closed. Unused historical slots do not block reopening. Other source kinds still require their owning loader to register the material identity.

The legacy startup project owner is isolated from editor layout and selection in the native authoring project module. It stages the default material instance before the rooted geometry transaction and updates the reserved material-editor binding only after success. The native geometry regression exercises cold valid and incompatible default-material records with the checked-in marker glTF import, saved editable geometry, and a file-backed section material. Invalid material records retain the imported geometry and original material; successful records restore the editable geometry and native material instance together.

Object Details can bind the selected face's existing region to a material asset. HAMS v8 persists slots and bindings; HAMS v2-v7 load with the default slot and retain their existing region metadata. The assignment survives save/reopen and continued editing. An entity-level material override remains separate and takes precedence over mesh sections while active. OBJ export retains its documented HAMS-only limitation for these assignments.

Additional connected work is still needed for:

- material-instance assignment across broader authoring cases;
- combining separate mesh objects while preserving and remapping their material-slot bindings;
- texture dependencies;
- general collision integration beyond the bound box contract;
- package ownership;
- broader topology-aware picking;
- showcase rebuild workflows through shared scene/asset-manager paths.

## Known limits

The current authoring mesh is a validated modeling foundation. Remaining work includes:

- broader non-manifold vertex-fan handling;
- incompatible-normal fan handling;
- generalized surface-connected Vertex/Edge Extrude beyond the bounded open-fan,
  connected or fan-disjoint compatible closed-fan, boundary-edge,
  pairwise-disjoint compatible interior-edge,
  simple-path, uniquely enclosed closed-cycle, and complete closed-fan cases;
- generalized closed-loop, branching, and broader weld/split/bridge workflows
  beyond the bounded face-backed boundary/interior batch and standalone loose-edge
  operations;
- general branching, consumed-seed, duplicate-traversal, and otherwise
  ambiguous loop-cut networks beyond the bounded compatible intersecting
  quad-strip operations;
- branching and broader interior edge-set bevel;
- broader hard-surface modeling profiles;
- broader automatic UV unwrap beyond the bounded planar-chart, cylindrical
  side-surface, and spherical/ellipsoidal surface projections;
- texture painting beyond the bounded UV Atlas Paint 64 pixel tile;
- broader material authoring beyond current bounded material-instance editing;
- full editor workflows for arbitrary authoring-file selection;
- complete scene/project serialization;
- interchange beyond HAMS, OBJ, binary PLY and binary STL;
- production showcase rebuild workflows;
- package-level authoring ownership completion.

The bounded fan extrusion remains limited to connected open fans and compatible
closed interior fan regions, including pairwise fan-disjoint batches. The loose-component,
boundary-edge, pairwise-disjoint compatible interior-edge, simple connected
interior-path, independent interior-path batch, uniquely enclosed closed-cycle,
branching-fan, and compatible single-sided interior-edge extrusion paths cover
their documented domains only. glTF and KTX2 material ownership continues
through the existing asset system.

### Staged production primitive expansion

Native editable grid, hollow tube, torus and upright capsule constructors use shared stable vertices, bounded descriptor capacities, real polygon topology and per-corner UVs. Grid dimensions and subdivisions, tube inner/outer radius and height, torus major/minor radius and both ring resolutions, and capsule radius, cylindrical height and hemisphere resolution are independently configurable through the public API. The three closed primitives preserve manifold connectivity; tube caps are flat with explicit hard edges, and parametric UV discontinuities retain explicit seams. The Scene Objects panel exposes all four through the native asset controller, with existing HAMS and manifest persistence. Existing primitive kind values are unchanged; new values extend the manifest vocabulary and older readers may reject new kinds. Regression sources cover exact topology counts, winding, UV ranges, bounds, invalid dimensions and capacities, scene creation, asset save and reload. Native procedural primitive runtime regressions pass in Windows Debug and Release; graphical workflow acceptance remains outstanding.

### Staged native modifier evaluation and authoring

The public modifier evaluator processes a caller supplied descriptor span against an immutable source. The inline editor recipe still holds sixteen entries. Mirror reflects positions and reverses face/UV winding, with an optional exact-plane one-sided weld; Array repeats the entire source including loose edges with a configurable local translation and checks the total against the source mesh capacity and the serialized 32 bit count. Shear, taper, twist and bend operate on local axial coordinates. Nonlinear deformation accepts triangles and polygons whose stored result remains planar within eight float epsilons of face extent and strictly convex; an inverted taper, unsafe bend, collapsed edges, invalid geometry or insufficient capacity rejects the entire evaluation. Existing component IDs, material-region/slot authority, edge metadata and corner UVs survive; added components receive fresh IDs. The collapsible Details modifier panel builds an ordered transient descriptor list scoped to the selected source revision, then uses the existing renderer/bounds/physics preview transaction. Apply bakes the result into one undoable native source edit, and Cancel preserves the original source. Stored recipes are available through explicit save/load; continuous evaluation after bake is outside this scope. Boolean, broader welding, nonplanar and concave nonlinear polygon handling and persistent modifier-stack authoring remain open; staged subdivision and planar solidify are described below. Regression sources cover topology, welded reflection, ordered repetition, deformation, capacity rejection, preview ownership, cancel, apply and undo/redo. Native modifier runtime regressions pass in Windows Debug and Release; graphical acceptance remains outstanding.

### Staged surface modifier expansion

The ordered native modifier evaluator now includes whole-mesh triangulation, one-level Catmull-Clark subdivision with adjustable linear-to-smooth interpolation, and positive thickness generation for valid coplanar open manifold sheets. Subdivision creates shared face/edge points, retains original vertex identities, generates fresh edge/face identities, respects explicit hard creases and boundary rules, interpolates face-corner UVs, and preserves material regions and split-edge seam flags. A union-find over face corners verifies connected vertex fans, reciprocal edge incidence and consistent winding before topology-changing surface operations. Solidify generates an oppositely wound back surface and bridges all real boundary loops, including holes, with hard side walls. The side UVs extend the original boundary edge chart at its physical texel density and thickness using the shared extrusion wall mapping; a coincident source UV pair receives an independent metre-space wall chart. Source and back-cap UVs are retained; an unrepresentable generated chart fails without source publication. Closed or noncoplanar shells, loose components, disconnected vertex fans and capacity-invalid outputs fail without source publication. The algorithm assumes geometrically valid, non-self-intersecting source polygons and does not certify arbitrary global self-intersection or curved-shell offsets. The existing editor modifier panel exposes all three additions; triangulation can precede nonlinear deformation in one stack. Regression sources cover cube counts and analytic vertex positions, hard creases, open-grid boundary rules, bow-tie rejection, a sheet with a hole, closed shell rejection and triangulate/twist composition. Native surface modifier runtime regressions pass in Windows Debug and Release; representative performance, graphical acceptance and a continuously evaluated dependency graph remain outstanding.

### Staged orthogonal Boolean modeling

Union, difference and intersection operate on a closed, consistently wound rectangular-face solid and an axis-aligned box cutter. Coordinate compression uses exact source and cutter float coordinates, not sampled voxels. Directed source boundary tiles certify occupancy on all three axes before candidate mutation; the output is rebuilt with shared grid vertices and checked for closed connected vertex fans. Cut material region is configurable through the public API; surviving source regions and interpolated rectangular corner UVs are preserved. New faces are flat with conservative explicit hard edges and seams. All output component IDs are fresh; mesh lineage and material bindings remain intact. The native modifier panel accepts independent comma-separated center and half extents. Capacity is bounded by 33 coordinates per axis, 4096 source faces, 262144 raster visits and the existing mesh descriptor. Empty, nonmanifold, slanted, curved and unsupported source geometry fails closed. Regression source covers analytic volume, through holes, cavities, material regions and point-touch rejection. Arbitrary mesh-to-mesh CSG, coplanar face simplification, live stack persistence and native/visual acceptance remain open.

### Staged persistent modifier recipes

Native authoring objects own reusable ordered modifier definitions independently of their baked source mesh. Store Recipe and Load Recipe in the Details panel explicitly transfer the editable list to/from that object. Save Asset writes the recipe inside the existing revisioned asset manifest (v6; v5 reads with an empty recipe). The public codec uses versioned, fixed-width hexadecimal binary32 fields, bounded counts, validated types/axes/parameters and caller-owned settings; malformed records do not publish a partially decoded recipe. The enclosing asset manifest retains atomic publication, and reload does not apply a recipe implicitly. Recipes remain reusable after geometry edits; evaluation is explicit and can reject incompatible source topology. This is persisted non-destructive authoring intent, not a continuously evaluated render modifier dependency graph, per-operation recipe history, or complete scene-document persistence. Regression sources cover exact finite float and unsigned material-region round trips, disabled entries, malformed input and four asset save/reload paths. Native modifier codec and scene-bridge regression suites pass in Windows Debug and Release; individual graphical acceptance remains outstanding.

### Staged automatic UV atlas authoring

Automatic unwrap creates orthonormal convex surface charts, joining compatible coplanar connected faces only when their projected interiors do not overlap. Explicit seams, hard edges, material boundaries and incompatible winding remain chart boundaries. Other convex faces receive separate charts, including projected nonplanar faces. A deterministic shelf pack uses a common projected texel-density scale and positive atlas padding (at least 1e-6); the final binary32 UV representation is checked for collapse and intra-chart overlap before publication. Limits: 4096 faces, 32768 corners, 64 corners per face, bounded projection/overlap work. Concave faces must first be triangulated, and no conformal/least-squares organic unwrap is claimed. The shared UV operator provides Preview/Apply/Cancel, native history and existing corner UV persistence. A collapsible Details UV Atlas displays actual committed or preview UVs, clips lines to the unit tile, highlights selected faces and seams, and supports canonical face picking on committed meshes. The display falls back explicitly to selected-face-only above 2048 lines. Regression sources cover coplanar charts, cube atlas density and seams, determinism, curved convex surfaces, malformed geometry/padding rejection, and real preview/undo/redo. Native UV runtime regressions pass in Windows Debug and Release; graphical usability acceptance remains outstanding; full interactive UV component manipulation remains open.

### Staged affine UV editing

The existing native UV atlas now exposes transactional island translations in both axes, 15-degree rotation in both directions, axis mirroring, and incremental uniform scaling. Selected-face rotation and mirroring are also available. The public affine operation supports independent axis scales, rotation in radians, an explicit pivot, and translation. The shortcut buttons use the unit tile center pivot. Island membership is captured from the original corner UV and explicit seam relationships, not re-evaluated during the edit. The existing modeling session owns preview, apply, cancel and history; no secondary UV state is persisted. Finite-range validation rejects out-of-range results before publication. Mesh and scene-connected regression sources cover exact rotation/translation, face-only mirroring, unchanged adjacent UVs, overflow rollback and undo/redo. In Pick: Face mode, enter both U and V offsets and choose Move Face or Move Island. At least one offset must be nonzero. Apply UV commits the preview and Cancel UV discards it. Numeric Transform accepts separate U and V scales, degrees, pivot coordinates and offsets. Choose Face Preview or Island Preview to scale, rotate about the specified pivot and then translate in one edit. Negative scales mirror the selection. Reset Values restores unit scales, zero rotation and offsets, and a centered pivot. Face Pivot and Island Pivot fill the pivot from the midpoint of the current UV bounds. Center fills both translation offsets to place that midpoint at (0.5, 0.5). Left, Right, Bottom and Top fill only the corresponding axis to align the current bounds with the unit tile. These presets measure the committed coordinates before draft scale and rotation. Use unit scales and zero rotation for exact edge alignment. The presets only fill the form. Choose the matching preview scope to see the edit. The form rejects zero scales, malformed numbers and identity settings. The evaluator rejects newly collapsed UV edges and lost or unexpectedly reversed nonzero corner turns after float storage. This local check does not certify global chart overlap. The atlas supports drag gestures with a movement guide and preview on release. Native affine UV runtime regressions pass in Windows Debug and Release; feature-specific graphical acceptance remains outstanding.

### Staged native sculpt strokes

The runtime evaluates ordered radial dabs on a polygonal authoring surface, with admission derived from live topology rather than the legacy 64-dab source-compatibility constant. Inflate and deflate use area-weighted vertex normals; Smooth uses simultaneous topological neighbor averages; Flatten projects toward an explicit local plane; Grab applies a bounded local displacement. The compact cubic falloff is zero outside the radius. Optional protection pins hard, explicit seam, boundary and wire-attachment vertices. Stable vertex/edge/face IDs, topology, material regions and corner UVs are retained. A private candidate evaluates the full stroke, rejecting non-finite or out-of-range results, zero-length edges, nearly collapsed triangles and face turns of 90 degrees or more per dab before publishing; global self-intersection is not certified. The interactive frame allowance estimates live-topology visits from actual source counts and reflected brush images; the caller-sized offline stroke is not capped by this scheduling allowance. Physical reserve slots are enumerated once per stroke, not per dab. The changed-vertex report counts unique vertices that received a stored displacement at any dab. The Details Sculpt Brush panel accepts one or more selected vertices. It captures all centers from the committed mesh in selection order, then evaluates one dab per center. Overlapping dabs accumulate and each uses the normals of the preceding result. Apply Brush commits one history entry. Cancel Brush discards the entire preview. Oversized selections fail together. Feature protection applies to every brush.

Pinch and Spread move vertices toward or away from the center in their local tangent planes. Relax smooths the tangential component of the neighbor displacement. Polish smooths only the normal component. Crease and Ridge pinch while lowering or raising the surface along its normal by up to one quarter of the radius. Twist rotates around a signed local axis by up to a quarter turn at full strength, fading to zero at the radius. Trim flattens only the positive side of the selected signed axis through each center. For example, Trim +Z lowers points above the center and leaves lower points alone. Existing Inflate, Deflate, Smooth, Flatten and Pull controls remain available. It uses the existing scene/render/physics preview, Apply/Cancel and undo/redo path. Authored polygon loops remain intact; accepted viewport hits update the visible preview during the drag, and release retains a single Apply/Cancel preview. Dynamic topology and generalized remeshing remain open. Analytic and scene-connected regression sources are authored. Native sculpt runtime regressions pass in Windows Debug and Release; representative performance and graphical workflow acceptance remain outstanding.

The native symmetry mask independently enables local-origin X, Y and Z reflection. Each
dab evaluates the nearest reflected brush on the same source snapshot; exact ties blend
displacements, and exact symmetry-plane vertices remain on their planes without
tolerance snapping. Twist reflects its axial direction with the appropriate handedness.
Selected mirror partners sharing an exact spatial orbit generate one dab in original
selection order; viewport capture freezes the chosen axes for the stroke. Existing
preview, Apply/Cancel, undo/redo and morph geometry persistence are authoritative.
Symmetry is off by default; the panel's axis choices are session-local. The geometry
and material/UV data, not the transient brush options, are persisted. Dynamic topology,
general remeshing and broad visual/usability acceptance remain separate work.

### Native primitive face topology

The editor creates cones with longitudinal quad bands and a true shared apex, which uses triangles rather than degenerate collapsed quads. The public ring-count constructor lets callers select the axial density; the legacy minimal cone constructor remains available. Flat vessel, cone, tree and grass caps use shared quad-dominant planar closures. Box, plane, grid, tube, torus and cubed sphere retain their authored quads; cylinder caps remain logical polygons, and UV sphere and capsule retain real pole triangles. Rendering may triangulate these polygons internally, but selection continues to use the original face IDs. Existing baked sources are not silently retopologized. Newly created native XZ planes use a +Y front face, matching the runtime plane and native grid. Existing stored sheets retain their original winding, and intentional underside-facing sheets can be authored by explicitly flipping the face. Vertex and undirected edge identities and UV correspondence are preserved during new plane construction. Signed extrusion follows the authored normal in either orientation.

### Staged native procedural vegetation

The native authoring API provides seeded tree and grass constructors. Trees contain individually closed tapered trunk and branch shells and low polygon crown lobes, with separate wood and foliage material regions. Grass uses closed, tapered and bent blade shells. Both now produce quad-sided editable topology with quad-dominant planar caps (odd counts may retain a real closing triangle), face-corner UVs, explicit seam and cap-edge markings, and reject invalid dimensions, excessive counts, insufficient capacities and degenerate output. Tree parameters require at least one branch and four radial segments; grass requires at least one blade. Requests are admitted using checked exact vertex, edge, face and scratch requirements, the supplied mesh descriptor, allocation success and geometry validity, rather than fixed branch, radial-segment or blade count ceilings. Repeated identical parameters and seed are intended to reproduce the same mesh within the same build. Native editor Tree and Grass actions use bounded defaults and a stable part-name-derived seed. The asset manifest stores the new kind and baked HAMS mesh; it does not store a live regeneration recipe. Older readers may reject the new kinds. Intersecting shells are not Boolean unions. Automatic texturing, species simulation, wind, terrain scattering and collision generation are not provided. Regression sources cover topology, UVs, seeds, failure cases and native asset save/reload. Earlier triangular vegetation passed Windows Debug and Release. The quad-topology correction requires its own exact hosted validation; existing baked assets retain their stored topology.

### Staged live modifier preview editing

Ordered modifier recipes now have validated insert, replace, remove and move operations. The Details modifier list supports per-entry enable/disable, reorder, remove and replacement from the parameter form, including while a modifier preview is active. The bridge records the exact descriptors associated with the visible candidate. Each accepted live edit evaluates the original committed source, not the preceding preview. Candidate mesh/render evaluation precedes scene replacement; failed evaluation or publication preserves the preceding preview and its cancellation baseline. Successful refreshes replace the visible candidate without changing source geometry, stored recipe or undo history. Cancel restores original geometry and bounds; Apply bakes once through the existing history transaction. The UI does not bake an empty or entirely disabled stack. Stored recipe loading is supported during preview; explicit Store Recipe remains available after cancel. Tests are authored for order-dependent evaluation, failure preservation, recipe mutations, unrelated preview isolation, revision exhaustion and cancellation. This is live editing of an explicit preview, not a persistent modifier dependency graph continuously evaluated during arbitrary source editing or scene load. Native modifier recipe and scene-bridge preview regressions pass in Windows Debug and Release; individual graphical acceptance remains outstanding.

### Staged harmonic curved-chart UV unwrap

The selected-face UV workflow can unwrap a connected triangular disk across non-hard, non-seam edges within the same material region, ignoring old implicit UV discontinuities. A face-corner union-find constructs cut-topology vertices, retaining distinct sides of explicit cuts. The solver requires consistently wound glued edges, a simple chart edge graph, disk Euler characteristic and one directed boundary cycle. Boundary arclength is mapped to a padded circle; interior UVs converge using uniform positive graph weights and bounded Jacobi iteration. Limits are 1,024 chart faces and 4,096 iterations, followed by pairwise triangle intersection and positive-winding checks at the actual stored float UV coordinates. The selected chart is published transactionally, with explicit seams at its shared boundary; other charts remain unchanged. Closed, multiply bounded, unsupported, nonconvergent or folded charts are rejected. This is harmonic disk parameterization, not least-squares conformal mapping, automatic seam cutting, global density optimization or whole-atlas repacking. The atlas now offers Unwrap Curved Chart and nearby Apply/Cancel using the shared modeling session. Its measured controls remain reserved when the canvas scrolls out of view. Analytic curved disk, seam boundary, determinism, closed surface rejection and scene-history regression sources are authored. Native harmonic UV runtime regressions pass in Windows Debug and Release; graphical and representative performance acceptance remain outstanding.

### Staged UV corner and edge authoring

The native atlas has face, UV corner and UV edge picking modes. Component picks remain subordinate to the canonical selected face, and are invalidated on object or geometry revision changes. Deterministic nearest-component picking prefers the selected face on coincident UVs; selected components are highlighted. Welded movement follows the connected face-corner fan only across shared edges with both UV endpoints continuous and no explicit seam. Each welded fan receives one identical stored target, preventing independent rounding from creating unintended seams. Split movement changes only the chosen corner or edge endpoints and explicitly marks affected shared edges as seams. The bounded runtime visits at most 4,096 faces per endpoint and accepts at most 4,096 corners per visited face. Exact finite U/V offsets use the existing preview, Apply/Cancel, mesh history and HAMS UV persistence path. Coordinates may leave the unit tile. The atlas provides nearby acceptance controls and clips component display to the tile. Regression sources cover continuous and discontinuous UV fans, near-equal UVs, explicit splitting, atomic overflow rollback and scene-connected preview/history. Pointer dragging and numeric movement use the same preview path. Multi-component selection, general stitching and topology editing remain open. Native UV component runtime regressions pass in Windows Debug and Release; graphical acceptance remains outstanding.

### Triangle refinement and relaxation

In Object Details, expand Modifiers. Refine Flat appends Triangulate and Loop at zero smoothing. Refine Smooth appends the same operations at full smoothing. Choose Preview Stack, then Apply Stack to bake one undoable edit or Cancel to keep the source. The individual Loop modifier accepts a smoothing factor from zero through one. It creates four triangles per triangle with one shared point per edge. Boundary and explicit crease edges split at their midpoints. Two incident creases use the boundary vertex rule and three or more pin the vertex. UVs interpolate separately on each side of a seam. Original vertex identities survive, while faces and edges are rebuilt. Repeating refinement multiplies face counts by four per level.

Relax performs one simultaneous neighbor average blended by the smoothing factor. Boundary vertices and endpoints of hard edges or explicit seams remain fixed. Both modifiers require consistently wound triangular surfaces with connected vertex fans and no loose geometry. Invalid capacity, collapse or a face turn of 90 degrees or more rejects the candidate. These local checks do not certify global self intersection. Older readers may reject recipes containing the new modifier kinds.

### Atlas dragging

In Face mode expand UV Atlas. Pick a face and drag with Drag: Face or Drag: Island. In corner and edge modes the Welded or Split setting controls the move. Press on the target, move at least three UI units and release inside the canvas. A guide shows the displacement. Release creates a preview, then Apply UV or Cancel UV resolves it. A shorter gesture selects the original hit. Leaving the canvas, losing capture or changing the layout, mode, object, selection or revision invalidates the drag. The guide does not continuously rebuild geometry.

### Binary geometry export

Export PLY and Export STL write the committed mesh in local coordinates beside the HAMS export using the same base name. Apply a preview before exporting its result. Exports replace their own destination only after the complete temporary output closes successfully.

PLY uses little endian binary positions, shared zero based vertex indices, polygon texcoord lists, material region numbers, smooth flags and an edge table with hard and seam flags. Readers may ignore optional properties. STL stores only oriented triangles and unit facet normals. Planar polygons use the modeling ear clipper with temporary storage for one polygon, including on meshes without spare face capacity. Loose edges, empty surfaces, unsupported polygons and degenerate facets fail. Isolated points have no STL representation. STL carries no units or material bindings and does not guarantee printability. Keep HAMS for continued editing.

### Face-normal calculation

Modeling operations and normal-based selection use a winding-oriented polygon normal in double precision before unit normalization. Face extrusion therefore applies the requested distance independently of the polygon scale. Degenerate face normals are rejected rather than used as an extrusion direction. The existing shaded-mesh normal policy remains separate from the modeling operation policy.


### Length-threshold refinement, viewport strokes and UV tile painting

The Refine modifier splits triangle edges longer than the positive local length once per entry. Shared midpoints and transition triangles preserve winding, corner UVs, seams, hard edges and material regions. Triangulate polygon input first. General retopology and continuous adaptive remeshing remain separate work; conservative endpoint coarsening is described below.

The Simplify modifier evaluates a separate endpoint-contraction triangle candidate. Choose Simplify in the native Modifiers panel; the default target is the current tessellated triangle count with zero displacement budgets. Set an explicit triangle target, maximum local-space and UV mapping displacements, and minimum local face-normal dot. It ranks admissible edges with accumulated plane quadrics and contracts independent connected one-rings in batches. Boundary vertices, explicit seams and hard edges, flat faces, discontinuous per-corner UV charts, and material boundaries are pinned. Folded/degenerate triangles, duplicate faces, invalid winding and disconnected vertex fans are rejected. The source mesh is retained until explicit Preview/Apply. The standalone API reports the achieved count and conservative vertex-correspondence error when a constrained target cannot be reached; the recipe rejects an unattainable target instead of baking a different one. Native HAMS persistence and recipe serialization continue through existing paths. The geometric bound does not certify global surface self-intersection or screen-space error, and does not install a runtime LOD automatically. Authored LOD generation/selection and dense visual/performance acceptance remain separate work.


In Vertex mode, set Brush: Viewport, choose a brush and drag with the Select tool over the committed triangle surface. Each accepted hit updates the visible preview and subsequent hits use that deformed surface. Release retains a single preview. Apply commits one history entry and Cancel discards the stroke. The capture grows with actual samples. The synchronous work budget admits strokes by live vertex, edge and face counts, independent of reserved capacity. Lost capture, allocation failure or excess work discards the entire stroke.

UV Atlas Paint 64 edits a 64 by 64 indexed pixel tile with 15 colors and transparency; separate Undo and Redo controls traverse committed edits on the current object. Switch Tool between Brush and Fill. Fill changes the region connected horizontally or vertically to the pressed pixel, including transparent pixels. Release inside the canvas to commit. A new edit discards redo only after a changed image is accepted. Project reload restores the image and clears its session history. TGA export stores straight alpha. Material assignment is separate. Arbitrary resolution remains open. Selected object projection is described below. Modeling project versions 2 and 3 store the committed tile and stored modifier recipe; version 1 reads with empty defaults. Version 4 also stores layer order, active layer, visibility and each layer’s indexed pixels. Version 3 adds a single manifest publication boundary for the immutable mesh generation and editor metadata. HAMS remains the native geometry format and does not contain the tile or project recipe. Full scene-document persistence remains open.

The separately validated modeling branch passed Windows Debug, Release and sanitizer suites on its exact candidate. Feature-specific graphical acceptance and integrated-candidate validation are still required.

### Triangle quality and quad recovery

In Modifiers use **Improve Triangles + Recover Quads** to append two editable stages. Preview before applying. Undo treats the applied stack as one edit. Store Recipe saves the stage order and parameters with the modeling project.

* Retriangulate considers neighboring coplanar triangle pairs. It replaces a diagonal only when the lower of the two mean ratio scores improves by more than Min gain (0 to 1). Equal scores, concave replacements, nonaffine corner UV mappings, region or smoothing changes, seams, hard edges and existing opposite diagonals are excluded. It uses one independent pass. Repeat explicitly for another pass.
* Recover Quads uses the existing pair scoring and protects marked seams even when corner coordinates match. The Diagonal setting is the minimum shared diagonal length divided by the mean perimeter edge length. The modifier requires matching normals and UVs. The source must have room for four corners per face.

These operations retain vertex positions. They do not generate a new cage for arbitrary curved surfaces.

### Paint layers

The Layer button cycles from the base through overlays in order. Add inserts above the selected layer. Hide and Show affect compositing and hidden layers reject edits. Raise and Lower move overlays relative to one another. Delete removes the selected overlay. The base stays at the bottom. Undo and Redo include layer operations and restore the corresponding layer for a stroke. Transparent ink exposes lower layers. The canvas and TGA export use the same visible composite. A flat visible base still saves as project v3. Layered projects use v4 and require a v4 reader.

With Paint on in the UV Atlas, choose Project Next Stroke on Object and drag on the selected object in Select mode. Escape cancels. The nearest triangle of that object supplies interpolated corner UVs. The brush traces one ray per pixel along the longer screen axis between input events and connects hits within one face and tile. Misses, face changes and tile boundaries break interpolation. Fill uses the first hit. The atlas previews the candidate until release. Coordinates repeat outside the unit tile. Projection respects other objects that obscure the selected surface. The single native atlas targets the default material base-color UV0 only. A face with a separate material binding cannot start a stroke; crossing one breaks the stroke without painting that region. UV1 base-color materials are unsupported for this atlas and applying paint to them is rejected. Separate per-slot paint atlases are not yet available. Use paint undo to reverse the entire stroke. Apply Paint to Base Color transfers a snapshot to an owned material. Further layer changes require another Apply. Save Asset preserves both states.

### Reopening a rigged scene

Finish any weight stroke, stop playback and cancel the active preview before saving the scene. Scene Save checkpoints the rest hierarchy, committed skin weights, clip slots and active slot with the existing native mesh, modifier, paint and material data. Reopen the scene and use the clip controls to preview the saved keys. The live playback cursor and undo stacks stay local to the editing session. A binding that no longer matches the edited geometry must be resolved before publishing. A standalone HAMS mesh stores geometry only.

In Game Authoring, enter Play and select an object with a saved native skin and clip. Choose Saved clip slot and the playback mode, then Play saved clip. Paused Step advances the fixed simulation clock by 16 or 17 milliseconds; Stop restores the authored scene. The runtime owns the deformed mesh and updates rendered geometry and bounds. Collision shapes do not deform with skinning, and clips do not autoplay from an editor preview slot.

### Curved Retopo

In Modifiers select Curved Retopo. Set Max error in local mesh units, then preview. This single pass considers adjacent triangles with compatible materials, smoothing and shared UVs. It skips creases, seams, folds and inverted charts. On a convex UV patch the original and candidate surfaces agree around the perimeter. The largest displacement occurs at the diagonal crossing. Constant UVs use the average normal projection instead. A flip requires a strict improvement in the worse triangle quality and must stay within the specified displacement. Each pass measures against its own input. Use Retriangulate for the existing coplanar rule.

Save Project also preserves rigs, committed skin bindings and clip slots. Rigged projects use project version 5 and embed the scene metadata in the editable namespace. The material and transform fields remain owned by the project. Reopen validates the complete hierarchy, mesh, weights and keys before publishing the replacement. Versions 1 through 4 retain their existing import paths.

In UV Atlas Paint, Duplicate inserts an independent copy above the active layer and selects it. The copy retains visibility. Merge Down combines a visible overlay with its visible neighbor below, including the base. Transparent pixels leave the lower color intact. Undo restores both images, their order and the upper selection. Save Project stores the resulting layers. History stays in the current editor session.

In Brush mode use Smaller and Larger to adjust radius in texels. Click the radius value to reset to one pixel. Atlas and projected strokes use the same filled disk for ink and erasing. The footprint clips at tile edges and may touch neighboring UV islands within its radius. A radius reaching the opposite corner covers the tile. Brush radius is an object session preference, like Fill mode. Saved pixels retain the result.

Dense geometry can reduce atlas UV wire guides to the selected face to keep the panel responsive; manual texture painting remains available because it edits the atlas rather than selecting unseen geometry. Finish active geometry previews before painting.

Flip Horizontal and Flip Vertical reflect the active visible paint layer across the tile center. Rotate Left and Rotate Right turn it by 90 degrees in the atlas. These actions preserve palette indices and transparency and use paint history. Mesh UVs and the applied material stay unchanged until their own editing or application commands.

Retriangulate and Curved Retopo can flip separate face pairs whose new diagonals meet at a vertex. A diagonal already present in the input remains protected. If multiple patches propose the same unordered vertex pair, only the first eligible proposal in edge traversal order is applied. Shared-face exclusion, seam, material, UV, winding and quality checks remain in force.

For a local pass, select adjoining triangles in Face mode and open Modifiers with an empty stack. Choose Retriangulate or Curved Retopo, set the minimum quality gain or maximum displacement, and choose Preview on Selected Faces. An edge can flip only when both incident triangles are selected. Apply Region commits the evaluated mesh as one history step. Cancel leaves the source unchanged. Zero qualifying flips create no preview. Save the mesh to preserve the result. The selection is transient and does not change the stored modifier recipe.

Viewport sculpting traces the screen segment since the previous pointer event against the surface visible at frame start. It samples the dominant pixel axis, admits centers at least a quarter brush radius apart and includes a distinct moving release endpoint. A stationary hold does not repeatedly deform its own preview. Each frame evaluates its ordered dabs together. The synchronous topology budget applies to that batch. Completed batches keep only a count and their last center for spacing. Missed surface hits, lost capture, failed allocation or an over-budget frame cancel the gesture rather than skipping required dabs. Apply Brush still creates a single undo step for the entire drag.

### Vessel

Choose Vessel in Scene Objects to start an editable tapered container. The default foot diameter is 0.32 m and the rim diameter is 0.50 m. Height is 0.40 m and thickness is 0.02 m. The native constructor takes foot and rim radii, height, thickness and segment count. It uses the existing shared ring and corner UV builder. The underside and inner floor are true quad-dominant planar caps, not unnecessary triangle fans (odd segment counts retain one closing triangle). The rim and both floors have hard transitions to the walls. Use Save Asset for the part and its recipe.

### Authored radial profiles

The native `henka_authoring_mesh_create_revolved_profile` constructor accepts a caller-authored sequence of positive radius and height pairs in local Y, with no repeated endpoint. Closed contours wrap into a hollow or toroidal solid; open contours close to the axis at both endpoint heights with the same planar cap topology as Vessel. Either input orientation is accepted and corrected to outward winding. Non-simple contours, touching/overlapping edges, zero-length segments, insufficient caller capacity or edge-pair validation budget, and precision-collapsed triangles fail without publishing a mesh. Corner UVs follow normalized section arc length and an explicit circumferential seam. Side smoothing is a caller choice; flat caps retain independent charts. The resulting HAMS is ordinary editable geometry. Choose **Revolve Profile** in the measured Scene Objects primitive grid to open a transient, scrollable point draft. The closed entry shares the existing primitive rows when space permits; expanded controls use the action viewport without replacing the hierarchy. Radius and height are in metres; Previous/Next and Add/Remove Point edit the ordered section, Segments controls angular resolution, and Axis Caps/Closed and Smooth/Flat are explicit choices. Create Profile validates the entire section and publishes through the existing native asset controller, editor registry, Scene Document and selection; Cancel Profile never publishes geometry. The section draft and other runtime UI state are not yet a persistent parametric recipe; saving and reopening retains the editable HAMS mesh and profile part kind, not the original parameter list. The editor obtains the exact geometry requirements, checks measured available working bytes and retains its ordinary editable reserve when larger than the minimum. The allocation estimate accounts for source and cloned editable owners and face payloads, not total renderer/allocator overhead; actual allocation failure remains transactional.

### Authored profile sweep

The native `henka_authoring_mesh_create_profile_sweep` API accepts a caller-authored
closed XY contour and an open object-local 3D polyline. It supports concave simple
profiles and either winding, with a nonparallel guide defining the initial
profile orientation. Corner rings follow the tangent bisector with minimal-rotation
frame transport; shared native side quads retain independent corner UVs based on
profile perimeter and path arc length. Optional end caps are native polygons,
with separate aspect-preserving planar UVs and hard boundaries. Requirements
report exact topology capacities and conservative contour edge-pair admission
work before allocation, rather than imposing a profile segment ceiling. Invalid
or degenerate contours, zero or reversing path spans, locally folded or collapsed
stored faces, insufficient capacity or failed allocations cannot publish a mesh.
The result is normal editable Henka geometry. This initial constructor does not
guarantee global separation of distant sweep segments, closed paths, adaptive
curve sampling, or varying profiles along a path; manual editor authoring
integration and packaged acceptance are separate gates.

### Polygon validation during a sculpt stroke

The first dab validates every face. Subsequent position writes invalidate only
the polygons incident to a vertex that moved during that dab. Unchanged polygons
retain their validated tessellation and normal. Every affected polygon still
checks its previous triangles before accepting a new tessellation. The stroke
keeps its cumulative changed vertex count independently of this per dab state.

A local instrumented comparison used a 32 by 32 quad grid and 96 inflate dabs
of radius 1.2 and strength 0.03. Dab centers were (2 + i % 28, 3 + floor(i / 28), 0)
for i from 0 through 95. Calls to the face tessellator fell from 99,328 to 2,176.
All 1,089 vertex positions matched the original output byte for byte in three
runs. These counts describe this workload only.
