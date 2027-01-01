# Model Loading

Henka Engine supports bounded OBJ and glTF 2.0/GLB loading paths for local project assets.

> **Primary interchange path:** glTF/GLB
> **Legacy/simple geometry path:** OBJ

## Contents

- [Shared import model](#shared-import-model)
- [OBJ support](#obj-support)
- [glTF and GLB support](#gltf-and-glb-support)
- [Materials and textures](#materials-and-textures)
- [Scene import](#scene-import)
- [OBJ limits](#obj-limits)
- [glTF input limits](#gltf-input-limits)
- [Failure behavior](#failure-behavior)
- [Current limitations](#current-limitations)
- [Sample assets](#sample-assets)

## Shared import model

All model and scene loader destinations must be zero-initialized before their
first load. A later successful load replaces the destination's owned data only
after the complete input has been validated. Invalid input, unreadable files,
and allocation failures leave an existing destination unchanged; callers can
therefore retry a failed reload without losing the previously loaded model or
scene.

## Supported input
The glTF path is the interchange geometry authority. OBJ and glTF both produce `henka_model_data`, which feeds the normal renderer mesh-upload boundary.

Imported geometry can carry:

- positions;
- normals;
- UV0 and UV1;
- normalized RGBA vertex colors;
- tangent frames with handedness;
- indexed or non-indexed triangle data.

Generated triangle normals are used when supported geometry omits normals. UV1 is preserved through model data and the renderer vertex stream. The built-in material shader selects UV0 or UV1 per mapped texture semantic.

### Explicit mesh reimport

`henka_assets_reload_obj_mesh` and `henka_assets_reload_gltf_mesh` refresh a
previously loaded manager-owned mesh through an explicit candidate-first
operation. The complete replacement source is parsed and uploaded before the
existing mesh payload is replaced. The borrowed `henka_mesh` identity remains
stable, so scene entities that already reference that mesh continue to point
at the refreshed payload. Mesh reimport does not mutate Scene Document state or
consume a scene render revision.

If source parsing, path resolution, upload, or another candidate step fails,
the existing mesh payload and asset metadata remain unchanged. A source failure
that enters the cache uses a path-specific manager-owned diagnostic mesh rather
than the manager's shared fallback object. Equivalent canonical path spellings
therefore return one stable borrowed mesh identity. That canonical mesh path
is bound to the importer family that first created the cache entry (OBJ or
glTF); calls through the other mesh load, reload, or retry API are rejected
instead of aliasing the existing payload. Failed retry leaves that identity,
payload, and metadata unchanged and leaves the retry output null.
`henka_assets_retry_failed_obj_mesh` and
`henka_assets_retry_failed_gltf_mesh` replace the diagnostic payload in place
after a successful candidate load, so existing scene references observe the
recovered mesh without pointer replacement. The same identity is retained by
later explicit reimport. File watching and automatic dependency-driven
reimport remain outside this contract.

### Explicit texture reimport

`henka_assets_reload_texture` and
`henka_assets_reload_texture_with_descriptor` refresh an existing manager-owned
file-backed texture through the same candidate-first boundary. The
descriptor-aware form selects the exact texture cache entry when one source
path is loaded for more than one semantic usage; the convenience form selects
the default color descriptor. The borrowed texture identity remains stable so
materials and scene entities continue to reference the refreshed payload.

The replacement is decoded, uploaded, checked against the configured texture
residency budget, and then committed in place. A source, decode, upload,
budget, or texture-revision failure leaves the previous payload, metadata,
revision, and residency accounting unchanged. Runtime-adopted and embedded
textures do not have a source-file reimport path. Automatic file watching and
dependency-driven reimport remain outside this contract.

## OBJ support

The OBJ loader accepts:

- comments and blank lines;
- Windows and Unix line endings;
- extra whitespace around tokens;
- vertex positions;
- texture coordinates;
- normals;
- computed face normals when normals are absent;
- triangle, quad, and bounded simple n-gon faces through deterministic ear-clipping triangulation, including concave polygons;
- positive and negative position, texture-coordinate, and normal indices;
- `o`, `g`, `s`, `mtllib`, and `usemtl` records as non-render statements;
- cached mesh loading through the asset manager;
- explicit retry after a failed cached source load is corrected.

A UTF-8 BOM is accepted only at the beginning of the OBJ source. Embedded NUL
bytes in file-based OBJ content are rejected instead of allowing a valid text
prefix to hide trailing data.

Asset-manager OBJ and glTF mesh loads require an empty output slot. Returned
meshes are borrowed manager-owned resources. A rejected or failed load
preserves a non-empty caller slot and leaves an empty slot empty.

Texture loads use the same output-slot rule and return borrowed manager-owned
textures. Texture fallback and residency behavior remain manager-controlled.

### OBJ limits

OBJ input is treated as untrusted file content.

| Limit | Current boundary |
| --- | --- |
| Source file or in-memory source | 16 MiB |
| Individual line | 4,096 bytes |
| Vertices in one face | 128 |
| Position/UV/normal arrays | Bounded |
| Emitted vertex/index arrays | Bounded by checked renderer limits |

Numeric values must parse completely and remain finite. Allocation growth uses checked addition and multiplication. File reads must seek successfully and return the complete expected byte count.

Inputs outside these limits fail without returning a partial model.

## glTF and GLB support

The bounded glTF path supports:

### Geometry and buffers

- triangle-list, triangle-strip, and triangle-fan primitives, normalized to the engine triangle-list model;
- glTF JSON with embedded data-URI buffers;
- GLB version 2 JSON/BIN containers;
- confined external `.bin` buffers for file loads;
- indexed and non-indexed accessors;
- positions, normals, tangents, UV0, UV1, and vertex colors;
- checked component conversion;
- generated triangle normals when normals are absent;
- multiple triangle primitives.

### Nodes and scenes

- node hierarchies with parent and cycle checks;
- selected top-level scene roots;
- TRS transforms;
- finite affine non-sheared matrix transforms;
- perspective cameras;
- orthographic cameras;
- bounded `KHR_lights_punctual` point, spot, and directional records.

Child nodes used as top-level scene roots are rejected as malformed input.

### Accessor validation

Optional vertex-attribute and index references must be nonnegative accessor indexes. Position, normal, and tangent accessors require their supported float shapes. UV and color integer accessors require normalized storage. Index accessors accept scalar unsigned byte, unsigned short, or unsigned int values.

Buffer views must remain inside their declared buffers. Accessor alignment, stride, component type, and element size are validated before publication.

### Matrix-authored nodes

Matrix-authored nodes are validated and decomposed into the runtime TRS contract before scene instantiation.

The importer rejects matrices containing:

- perspective terms;
- singular axes;
- shear;
- non-finite values.

The original local and computed world matrices remain available in CPU scene data for valid matrix-authored nodes.

### glTF input limits

| Limit | Current boundary |
| --- | --- |
| Aggregate source/container | 64 MiB |
| Supported JSON table | 256 entries |
| JSON nesting | Bounded |
| Renderer output | Bounded by renderer mesh-element limits |

GLB headers must declare the exact input length. The first chunk must be one aligned JSON chunk. Duplicate JSON or BIN chunks are rejected.

External buffer URIs are resolved beneath the model directory. Rooted paths, traversal paths, and URI-like paths are rejected.

The importer accepts material and punctual-light extensions that map to the shared renderer model. Unsupported entries in `extensionsUsed` or `extensionsRequired` fail the load. Node mesh, camera, and punctual-light references must be valid in-range indexes. Camera fields require finite positive ranges and far planes beyond near planes. A node may use matrix or TRS transform representation according to the glTF contract.

## Materials and textures

Material mapping uses the shared scene material and asset-manager contracts. Henka currently has one material authority for these imported values: the shared `henka_material` model.

`henka_assets_load_gltf_mesh_with_material` returns a material instance using imported glTF scalar controls and source-relative image dependencies through the descriptor-aware texture cache.

Omitted glTF metallic and roughness factors default to one, including primitives
without an assigned material. The emissive color is multiplied by unit strength
unless an explicit emissive-strength extension overrides it. Native authoring
material defaults are unchanged.

Supported material data includes:

- core glTF PBR metallic-roughness factors;
- explicit glTF `COLOR_0` as a mesh-owned multiplier for the lit base RGB/alpha,
  including texture and factor multiplication and MASK shadow coverage; primitives
  without that attribute retain neutral white, even when sharing a material.
- alpha mode;
- double-sided state;
- `KHR_materials_ior`;
- transmission factor and transmission texture;
- bounded `KHR_materials_volume` attenuation and thickness controls;
- specular controls;
- clearcoat;
- sheen;
- emissive strength.

Texture semantic validation remains centralized in `henka_material_validate`.

### Live mesh streams

The native mesh stream API allocates two caller-sized native triangle buffers.
Explicit orthonormal vertex frames, colors, UVs and topology are validated before
submitting into the inactive buffer; a rejected or failed upload preserves the
previous drawable mesh. Successful submissions publish only the admitted draw
range and reuse the same GPU allocations. Zero/zero submissions publish no
drawable mesh. The current mesh is a borrowed mesh identity: reattach the result
after each successful submission, detach the scene before destroying the stream,
and do not destroy borrowed buffers directly. This is a runtime geometry path
for particles, trails and live authoring, not a persisted asset format or a
complete particle system.

### Manager-owned material assets

`henka_assets_load_gltf_material_asset` caches a material by canonical glTF source identity and returns a stable manager-owned asset.

`henka_assets_save_native_material_file` writes a root-confined `.material`
file, and `henka_assets_load_native_material_asset` loads it into the same
manager-owned material cache used by imported definitions. Version 2 files
store validated non-terrain material values and manager-owned texture
dependencies by their reloadable source paths, including each dependency's
validated sampling descriptor. The runtime shader and material name remain
runtime authorities and are supplied or assigned outside the file. Version 2
preserves texture color space, filtering, wrapping, mipmap, orientation, usage,
and anisotropy settings. The loader accepts legacy version 0 files without a
version key and version 1 files with slot-default texture descriptors;
malformed or newer unsupported versions fail closed. Material files are
limited to 64 KiB. Embedded NUL bytes are rejected as malformed source content.

`henka_assets_reload_native_material_asset` parses and validates a complete
candidate before updating the existing asset identity. A failed source or
dependency load leaves the previous material and revision intact. Assigning a
definition to a scene entity records its borrowed identity; callers then use
`henka_assets_refresh_scene_material_bindings` to copy the current definition
into the scene while preserving explicit overrides.

Version 3 is emitted for enabled terrain-layer materials. It preserves all four
layers' base color, metallic and roughness factors, metre-scale texture mapping,
normal strength, and optional base-color, normal and metallic-roughness
texture sources with their sampling descriptors. Non-terrain materials still
emit the identical version 2 schema; versions 0–2 load with terrain layers
disabled. Native scene material metadata can embed either version 2 or 3.
Texture references in every layer must resolve to manager-owned textures with
durable reloadable source paths in the correct project root. This persists the
material definition, not a terrain region's weight field or geometry; those
remain separate terrain authorities.

Material loads require an initialized empty output slot. Rejected or failed loads preserve a non-empty caller slot, and composite mesh-plus-material loads commit both outputs only after the complete operation succeeds.

Scenes can copy the current material value through `henka_assets_get_material_asset_material`.

Reload follows a candidate-first transaction:

1. parse the source;
2. resolve dependencies;
3. validate material semantics;
4. publish the complete candidate.

A failed parse, path, dependency, or semantic validation leaves the previous manager-owned material and stable identity intact.

Game Authoring can persist a standalone manager-owned material definition by its
canonical `material_path`. Capture requires the definition to belong to the
project asset manager and expose a source identity that the manager can resolve
again. Reload resolves that identity through the manager and rebinds the live
scene entity transactionally. Unknown or embedded material slots fail closed
instead of being copied into inline document state.

### Material instances

A manager-owned definition can create a stack-owned `henka_material_instance`. Instances retain definition shader and semantic texture dependencies while supporting validated local overrides for scalar, color, alpha, and render-state values.

`henka_assets_refresh_material_instance` pulls the latest definition revision transactionally and preserves explicit overrides.

`henka_assets_get_material_asset_dependencies` exposes borrowed semantic texture edges. Callers can inspect each texture's source metadata through the asset manager.

Game Authoring persists scalar and render-state overrides for a manager-owned
material instance together with the definition's canonical `material_path`.
Reload resolves the manager definition first, then overlays the pointer-free
authored values while retaining the definition's shader and texture
dependencies. Supported non-terrain texture overrides are persisted as
confined source-path identities and resolved through the asset manager during
reload. Terrain dependency overrides remain rejected because terrain resources
retain their manager-owned authority. Unsupported dependency state is never
silently converted into inline material state.

## KTX2 and Basis texture dependencies

`KHR_texture_basisu` can select external or embedded KTX2 images.

The texture boundary validates:

- KTX2 container bounds;
- dimensions;
- layers and faces;
- complete bounded mip chains;
- semantic color-space compatibility;
- selected GPU-format capability.

Supported OpenGL upload targets include, when advertised by the active context:

- BC1 RGB/RGBA;
- BC3;
- BC5;
- BC7;
- ETC2;
- ASTC 4x4;
- RGBA8 fallback for supported uncompressed/Basis cases.

Basis normal maps prefer BC5 or ETC2-RG. BC7 and ASTC RGBA are valid compressed alternatives. BC1 and BC3 are excluded from normal-map transcode selection.

Native compressed payloads require matching GPU capability. Exact selected mip bytes participate in renderer memory accounting.

The same checked KTX2 boundary handles external images, data URIs, and bufferView-backed images. These sources remain manager-owned dependencies.

An allocation-free little-endian container preflight checks the declared metadata and level index ranges against the supplied bytes and checks Zstd/Zlib inflation sizes against the existing decoded-byte policy before libktx allocates images. Libktx remains the semantic format/DFD authority; its metadata-only load supplies a second checked inflated-size gate before image loading. The transcode-enabled and native RGBA8 fallback paths share the container preflight. With the optional transcoder disabled, admitted uncompressed RGBA8 KTX2 levels are validated individually and uploaded from their exact supplied bytes through the same OpenGL texture transaction, rather than discarding lower levels and regenerating them. Resident mip counts and bytes reflect the supplied chain, even when mip generation is disabled. The native fallback does not enable top-mip residency requests; those still require the transcoder path. This closes the malformed-container allocation path, not every possible decoder or transcode working-set risk.

### Residency support

Manager-owned KTX2 textures support:

- synchronous bounded top-mip residency requests;
- deterministic distance and semantic-slot priority;
- active-frame pinning;
- revision-checked stale-request cancellation;
- deterministic trim-to-budget;
- an opt-in Windows worker for bounded source reads.

Validation and GPU upload remain render-thread work. Automatic policy eviction, broader background decode, cross-backend capability coverage, and the final visual stress matrix remain future work.

## Scene import

`henka_model_scene_data_load_gltf` loads the bounded CPU-side scene representation.

Scene data preserves:

- per-primitive material bindings;
- selected scene roots;
- node parentage;
- local and world matrices;
- cameras;
- punctual lights.

Scene data stays CPU-owned until manager/renderer instantiation publishes dependent meshes and material instances.

Instantiation applies the first active glTF camera and publishes active punctual lights into the runtime scene. The runtime owns stable local-light slots with dynamically allocated sparse extension beyond the four legacy inline slots. Instantiation builds imported entities and Scene-wide camera/light bindings in an independent candidate, then publishes the complete candidate; allocation, representability, invalid descriptor or revision failures leave the target scene and revision watermarks unchanged. Authored light capacity is independent of rendering capacity. The GL renderer admits enabled lights according to the measured uniform-block capacity and compatible linked material shaders, or fails explicitly without omitting authored data. The first four enabled lights retain the legacy uniforms.

A valid scene may contain cameras, lights, and nodes without mesh buffers. Mesh-bearing scenes require valid bounded buffers and accessors. Triangle-list, triangle-strip, and triangle-fan primitives are normalized to the same triangle-list runtime representation; point and line modes remain unsupported.

`henka_model_scene_data_set_active_scene` selects another validated scene before instantiation. `henka_assets_set_gltf_scene_active_scene` provides the manager-owned equivalent. Invalid indexes leave the current selection unchanged.

## Failure behavior

Missing, malformed, truncated, oversized, and unsupported OBJ/glTF source content follows the bounded asset-source failure path.

For source failures:

- the engine logs the failure;
- no partial model is returned;
- the Sandbox remains operational where fallback use is valid;
- the asset manager can provide the visible fallback mesh;
- failed cached source loads can be retried after correction;
- `henka_assets_load_gltf_mesh` uses the same canonical cache identity and transactional retry contract as OBJ meshes;
- existing successful meshes remain owned by their established owner.

Allocation, renderer, and other runtime failures are returned as runtime errors. They are not cached as successful source loads.

Malformed faces, empty meshes, invalid indexes, non-finite values, degenerate triangles, and unsafe allocation requests are rejected before renderer upload.

## Current limitations

Current model/import gaps include:

- MTL material import;
- skeletal animation;
- skinning;
- morph targets;
- automatic materialization of imported model-node hierarchies as separately
  editable scene objects;
- complete editor import workflows;
- compressed glTF buffer extensions outside the supported boundary;
- production refraction and layered-volume rendering for imported materials;
- broader cross-backend compressed-texture validation.

The native `.material` format supplies file-backed definition and reload
authority. A complete editor material-library and broader end-user material
authoring workflow remain outside this format's current scope.

## Sample assets

- `assets/models/henka_marker.obj` is the OBJ loader sample used by tests.
- `assets/models/henka_marker.gltf` is the embedded-buffer glTF sample used by the Sandbox.
