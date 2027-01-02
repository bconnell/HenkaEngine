#ifndef HENKA_AUTHORING_MESH_H
#define HENKA_AUTHORING_MESH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <henka/math.h>
#include <henka/result.h>

/* Polygonal authoring data. Logical IDs are opaque, monotonic handles
 * for the mesh lifetime. Physical storage follows the caller's explicit
 * descriptor and is reusable after deletion. Defaults are reserve choices,
 * not engine-wide capacity limits. */
#define HENKA_AUTHORING_MESH_DEFAULT_MAX_VERTICES 4096U
#define HENKA_AUTHORING_MESH_DEFAULT_MAX_EDGES 8192U
#define HENKA_AUTHORING_MESH_DEFAULT_MAX_FACES 2048U
#define HENKA_AUTHORING_MESH_DEFAULT_MAX_FACE_CORNERS 8U
/* Historical source compatibility constants. These are NOT engine limits. */
#define HENKA_AUTHORING_MESH_HARD_MAX_VERTICES 65536U
#define HENKA_AUTHORING_MESH_HARD_MAX_EDGES 131072U
#define HENKA_AUTHORING_MESH_HARD_MAX_FACES 65536U
/* Legacy compatibility value for callers that used the former 32-corner
 * operator ceiling. Face storage and modeling operators use descriptor/resource
 * limits instead; this value is not a hard face-corner limit. */
#define HENKA_AUTHORING_MESH_HARD_MAX_FACE_CORNERS 32U

typedef uint32_t henka_authoring_vertex_id;
typedef uint32_t henka_authoring_edge_id;
typedef uint32_t henka_authoring_face_id;
typedef uint32_t henka_authoring_material_slot_id;

#define HENKA_AUTHORING_INVALID_ID UINT32_MAX
#define HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID 0U
#define HENKA_AUTHORING_MATERIAL_ASSET_PATH_BYTES 4096U

typedef struct henka_authoring_material_slot
{
    henka_authoring_material_slot_id id;
    /* Empty only for the default slot, which uses the instance/default
     * material. Other paths identify manager-owned material assets. The
     * returned path is borrowed and remains valid until the mesh is mutated. */
    const char* material_asset_path;
} henka_authoring_material_slot;

typedef struct henka_authoring_mesh henka_authoring_mesh;
typedef struct henka_authoring_mesh_history henka_authoring_mesh_history;

typedef struct henka_authoring_mesh_desc
{
    size_t max_vertices;
    size_t max_edges;
    size_t max_faces;
    size_t max_face_corners;
} henka_authoring_mesh_desc;

typedef struct henka_authoring_vertex
{
    henka_authoring_vertex_id id;
    henka_vec3 position;
    henka_vec2 uv;
    uint32_t material_region;
    bool active;
} henka_authoring_vertex;

typedef struct henka_authoring_edge
{
    henka_authoring_edge_id id;
    henka_authoring_vertex_id vertices[2];
    henka_authoring_face_id faces[2];
    size_t face_count;
    bool hard;
    bool seam;
    bool active;
} henka_authoring_edge;

typedef struct henka_authoring_face
{
    henka_authoring_face_id id;
    size_t corner_count;
    henka_authoring_vertex_id* vertices;
    henka_authoring_edge_id* edges;
    henka_vec2* uvs;
    uint32_t material_region;
    bool smooth;
    bool active;
} henka_authoring_face;

typedef struct henka_authoring_mesh_counts
{
    size_t vertices;
    size_t edges;
    size_t faces;
} henka_authoring_mesh_counts;

typedef struct henka_authoring_render_vertex
{
    henka_vec3 position;
    henka_vec3 normal;
    henka_vec4 tangent;
    henka_vec2 uv;
    uint32_t material_region;
} henka_authoring_render_vertex;

typedef struct henka_authoring_render_section
{
    henka_authoring_material_slot_id material_slot_id;
    size_t first_index;
    size_t index_count;
} henka_authoring_render_section;

typedef struct henka_authoring_render_data
{
    henka_authoring_render_vertex* vertices;
    size_t vertex_capacity;
    size_t vertex_count;
    uint32_t* indices;
    size_t index_capacity;
    size_t index_count;
    /* Optional derived draw grouping. When omitted, evaluation preserves the
     * legacy face-order output. When provided, indices are grouped by stable
     * material slot ID and sections address contiguous index ranges. */
    henka_authoring_render_section* sections;
    size_t section_capacity;
    size_t section_count;
} henka_authoring_render_data;

henka_authoring_mesh_desc henka_authoring_mesh_desc_default(void);
/* Checked byte count of the initial mesh owner, component arrays, lookup
 * tables and default material reserve. Excludes future face payloads,
 * additional materials and allocator overhead. No allocation is performed. */
henka_result henka_authoring_mesh_desc_storage_bytes(
    const henka_authoring_mesh_desc* desc,size_t* out_bytes);
henka_result henka_authoring_mesh_create(const henka_authoring_mesh_desc* desc, henka_authoring_mesh** out_mesh);
void henka_authoring_mesh_destroy(henka_authoring_mesh* mesh);
henka_result henka_authoring_mesh_clone(const henka_authoring_mesh* source, henka_authoring_mesh** out_mesh);
henka_result henka_authoring_mesh_copy(henka_authoring_mesh* destination, const henka_authoring_mesh* source);
henka_authoring_mesh_counts henka_authoring_mesh_get_counts(const henka_authoring_mesh* mesh);
/* Returns the bounded physical capacities for the authoring storage. */
henka_authoring_mesh_desc henka_authoring_mesh_get_desc(const henka_authoring_mesh* mesh);
/* Ensure at least the requested physical preparation capacity, without
 * shrinking any existing reserve. Stable component IDs, lineage, material
 * assignments, face UVs, hard/seam state and live topology remain intact.
 * Borrowed component pointers may be invalidated only by a successful
 * growth. An unsuccessful request leaves the mesh entirely unchanged. */
henka_result henka_authoring_mesh_reserve(henka_authoring_mesh* mesh,
    const henka_authoring_mesh_desc* minimum);

/* Enumerates active logical IDs in deterministic physical-slot order. The
 * ordinal is a storage position, not the logical ID and is never used for
 * identity resolution. */
henka_result henka_authoring_mesh_get_vertex_id_at(
    const henka_authoring_mesh* mesh,
    size_t physical_slot,
    henka_authoring_vertex_id* out_id);
henka_result henka_authoring_mesh_get_edge_id_at(
    const henka_authoring_mesh* mesh,
    size_t physical_slot,
    henka_authoring_edge_id* out_id);
henka_result henka_authoring_mesh_get_face_id_at(
    const henka_authoring_mesh* mesh,
    size_t physical_slot,
    henka_authoring_face_id* out_id);
/* Resolves one active stable logical ID to its current bounded physical slot.
 * Slots are storage/cache indexes only and must not be persisted as identity. */
henka_result henka_authoring_mesh_get_vertex_slot(
    const henka_authoring_mesh* mesh,
    henka_authoring_vertex_id id,
    size_t* out_physical_slot);
henka_result henka_authoring_mesh_get_edge_slot(
    const henka_authoring_mesh* mesh,
    henka_authoring_edge_id id,
    size_t* out_physical_slot);
henka_result henka_authoring_mesh_get_face_slot(
    const henka_authoring_mesh* mesh,
    henka_authoring_face_id id,
    size_t* out_physical_slot);
bool henka_authoring_mesh_validate(const henka_authoring_mesh* mesh);
/* Returns bounds from active source vertices. */
henka_result henka_authoring_mesh_get_bounds(
    const henka_authoring_mesh* mesh,
    henka_vec3* out_center,
    henka_vec3* out_extents);

henka_result henka_authoring_mesh_add_vertex(henka_authoring_mesh* mesh, henka_vec3 position, henka_vec2 uv, uint32_t material_region, henka_authoring_vertex_id* out_id);
henka_result henka_authoring_mesh_remove_vertex(henka_authoring_mesh* mesh, henka_authoring_vertex_id id);
const henka_authoring_vertex* henka_authoring_mesh_get_vertex(const henka_authoring_mesh* mesh, henka_authoring_vertex_id id);
henka_result henka_authoring_mesh_set_vertex_position(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id id,
    henka_vec3 position);
henka_result henka_authoring_mesh_set_vertex_uv(henka_authoring_mesh* mesh, henka_authoring_vertex_id id, henka_vec2 uv);

/* Adds one bounded standalone edge between two distinct active vertices. The
 * edge may later become face-backed through add_face, but it is valid with no
 * incident faces and remains a stable source component while face-less. It can
 * be removed explicitly before it is consumed by a face. Duplicate endpoint
 * pairs and invalid vertices are rejected. */
henka_result henka_authoring_mesh_add_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id first_vertex_id,
    henka_authoring_vertex_id second_vertex_id,
    bool hard,
    henka_authoring_edge_id* out_id);
henka_result henka_authoring_mesh_remove_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id id);

henka_result henka_authoring_mesh_add_face(henka_authoring_mesh* mesh, const henka_authoring_vertex_id* vertices, size_t corner_count, uint32_t material_region, bool smooth, henka_authoring_face_id* out_id);
henka_result henka_authoring_mesh_remove_face(henka_authoring_mesh* mesh, henka_authoring_face_id id);
const henka_authoring_face* henka_authoring_mesh_get_face(const henka_authoring_mesh* mesh, henka_authoring_face_id id);
/* Winding-oriented unit polygon normal; no absolute area cutoff.
 * Degenerate faces return INVALID_ARGUMENT without changing output. */
henka_result henka_authoring_mesh_get_face_normal(
    const henka_authoring_mesh* mesh, henka_authoring_face_id id, henka_vec3* out);
const henka_authoring_edge* henka_authoring_mesh_get_edge(const henka_authoring_mesh* mesh, henka_authoring_edge_id id);
henka_result henka_authoring_mesh_set_face_material_region(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id id,
    uint32_t material_region);
/* Material-region IDs identify authored geometry surfaces. Stable material
 * slot IDs are a separate mesh-owned mapping to material asset paths. New
 * meshes begin with default slot 0, whose empty path uses the object's normal
 * instance/default material. Unassigned regions resolve to slot 0. */
henka_result henka_authoring_mesh_add_material_slot(
    henka_authoring_mesh* mesh,
    const char* material_asset_path,
    henka_authoring_material_slot_id* out_slot_id);
size_t henka_authoring_mesh_get_material_slot_count(
    const henka_authoring_mesh* mesh);
/* Caller provides one output entry per stable slot ID. Only face-referenced
 * slots receive borrowed paths (slot zero is the empty string); unused slots
 * are NULL. The source remains authoritative and output is unchanged on an
 * invalid argument. One validated traversal, independent of render density. */
henka_result henka_authoring_mesh_get_referenced_material_paths(
    const henka_authoring_mesh* mesh, const char** paths, size_t slot_count);
henka_result henka_authoring_mesh_get_material_slot_at(
    const henka_authoring_mesh* mesh,
    size_t ordinal,
    henka_authoring_material_slot* out_slot);
henka_result henka_authoring_mesh_get_material_slot_path(
    const henka_authoring_mesh* mesh,
    henka_authoring_material_slot_id slot_id,
    const char** out_material_asset_path);
henka_result henka_authoring_mesh_set_region_material_slot(
    henka_authoring_mesh* mesh,
    uint32_t material_region,
    henka_authoring_material_slot_id slot_id);
henka_result henka_authoring_mesh_get_region_material_slot(
    const henka_authoring_mesh* mesh,
    uint32_t material_region,
    henka_authoring_material_slot_id* out_slot_id);
henka_result henka_authoring_mesh_set_face_smoothing(henka_authoring_mesh* mesh, henka_authoring_face_id id, bool smooth);
henka_result henka_authoring_mesh_set_face_corner_uv(henka_authoring_mesh* mesh, henka_authoring_face_id id, size_t corner, henka_vec2 uv);
henka_result henka_authoring_mesh_get_face_corner_uv(const henka_authoring_mesh* mesh, henka_authoring_face_id id, size_t corner, henka_vec2* out_uv);
henka_result henka_authoring_mesh_set_edge_hard(henka_authoring_mesh* mesh, henka_authoring_edge_id id, bool hard);
henka_result henka_authoring_mesh_set_edge_seam(henka_authoring_mesh* mesh, henka_authoring_edge_id id, bool seam);
bool henka_authoring_mesh_edge_is_seam(const henka_authoring_mesh* mesh, henka_authoring_edge_id id);

size_t henka_authoring_mesh_get_vertex_edge_count(const henka_authoring_mesh* mesh, henka_authoring_vertex_id vertex_id);
henka_result henka_authoring_mesh_get_vertex_edge_at(const henka_authoring_mesh* mesh, henka_authoring_vertex_id vertex_id, size_t ordinal, henka_authoring_edge_id* out_edge_id);
size_t henka_authoring_mesh_get_edge_face_count(const henka_authoring_mesh* mesh, henka_authoring_edge_id edge_id);
henka_result henka_authoring_mesh_get_edge_face_at(const henka_authoring_mesh* mesh, henka_authoring_edge_id edge_id, size_t ordinal, henka_authoring_face_id* out_face_id);
bool henka_authoring_mesh_edge_is_boundary(const henka_authoring_mesh* mesh, henka_authoring_edge_id edge_id);
/* Reconstructs likely authoring quads from compatible adjacent triangle
 * pairs. The operation replaces paired face loops transactionally,
 * preserving material boundaries, hard edges, winding, and UV seams.
 *
 * minimum_normal_dot controls surface continuity (0..1).
 * minimum_diagonal_ratio prefers likely former quad diagonals over perimeter
 * edges. uv_epsilon prevents merging across per-corner UV seams. */
henka_result henka_authoring_mesh_recover_quads(
    henka_authoring_mesh* mesh,
    float minimum_normal_dot,
    float minimum_diagonal_ratio,
    float uv_epsilon,
    size_t* out_merged_pairs);

/* Original corner offsets preserve face IDs and per-corner UVs. A successful
 * NULL result denotes the allocation-free fan. Otherwise the caller owns
 * corner_count - 2 triples and releases them with henka_free. */
typedef struct henka_authoring_triangle_corners
{
    size_t corner[3];
} henka_authoring_triangle_corners;

henka_result henka_authoring_mesh_face_tessellation(
    const henka_authoring_mesh* mesh, henka_authoring_face_id id,
    henka_authoring_triangle_corners** out);

static inline henka_authoring_triangle_corners henka_authoring_triangle_at(
    const henka_authoring_triangle_corners* triangles, size_t index)
{
    const henka_authoring_triangle_corners fan = {{0U, index + 1U, index + 2U}};
    return triangles ? triangles[index] : fan;
}

/* Converts polygons to deterministic triangles and computes normals from
 * winding plus smooth-face and hard-edge intent. Output buffers are borrowed.
 * Counts are cleared before validation and remain zero on failure. */
henka_result henka_authoring_mesh_evaluate(const henka_authoring_mesh* mesh, henka_authoring_render_data* out_data);

/* Owned triangle positions and indices preserve native source vertex
 * identity and the same face-order tessellation as render evaluation.
 * Loose vertices/edges do not enter the face geometry. Distinct source
 * IDs are never merged merely because their positions coincide.
 * The output must be zero initialized; only success publishes it. */
typedef struct henka_authoring_triangle_geometry
{
    henka_vec3* positions;
    uint32_t* indices;
    uint32_t vertex_count;
    uint32_t index_count;
} henka_authoring_triangle_geometry;
henka_result henka_authoring_mesh_export_triangle_geometry(
    const henka_authoring_mesh* mesh,henka_authoring_triangle_geometry* out_geometry);
void henka_authoring_triangle_geometry_destroy(henka_authoring_triangle_geometry* geometry);


/* History grows with successful allocation. Zero max_steps retains every
 * checkpoint until explicitly destroyed; a positive max_steps is a caller
 * selected retention policy (including the initial checkpoint).
 * History stores topology snapshots for the mesh lineage passed at
 * creation. Checkpoint after a successful edit; the initial mesh is captured
 * at history creation. Meshes from another lineage are rejected even when
 * their descriptors match, while transactional clones from the owner lineage
 * remain valid history subjects. Checkpoints may grow capacity. Undo and
 * redo require the current checkpoint capacity and restore the capacity
 * of the destination snapshot along with the geometry. */
henka_result henka_authoring_mesh_history_create(const henka_authoring_mesh* initial_mesh, size_t max_steps, henka_authoring_mesh_history** out_history);
void henka_authoring_mesh_history_destroy(henka_authoring_mesh_history* history);
henka_result henka_authoring_mesh_history_checkpoint(henka_authoring_mesh_history* history, const henka_authoring_mesh* mesh);
bool henka_authoring_mesh_history_can_undo(const henka_authoring_mesh_history* history);
bool henka_authoring_mesh_history_can_redo(const henka_authoring_mesh_history* history);
/* Publish a prepared history destination before moving either stack.
 * Success transfers ownership of candidate to publish. On failure publish
 * must leave the live mesh intact and the caller retains its history.
 * The callback must not reenter or destroy this history. */
typedef henka_result (*henka_authoring_history_publish_fn)(
    void* context, henka_authoring_mesh* candidate);
henka_result henka_authoring_mesh_history_publish(
    henka_authoring_mesh_history* history, henka_authoring_mesh* mesh, bool undo,
    henka_authoring_history_publish_fn publish, void* context);
henka_result henka_authoring_mesh_history_undo(henka_authoring_mesh_history* history, henka_authoring_mesh* mesh);
henka_result henka_authoring_mesh_history_redo(henka_authoring_mesh_history* history, henka_authoring_mesh* mesh);

/* Versioned bounded persistence. Loading parses into a candidate and swaps it
 * only after complete validation, retaining the prior mesh on every failure. */
henka_result henka_authoring_mesh_save_file(const henka_authoring_mesh* mesh, const char* path);
/* Publish a closed HAMS file at a new path without replacing an existing file. */
henka_result henka_authoring_mesh_save_file_new(const henka_authoring_mesh* mesh, const char* path);
/* Compare current-format canonical HAMS bytes using bounded streaming I/O.
 * Older or modified bytes yield matches=false, while I/O errors fail closed. */
henka_result henka_authoring_mesh_matches_file(const henka_authoring_mesh* mesh,const char* path,bool* out_matches);
/* Writes the supported geometry/UV subset of an authored mesh as OBJ. Face
 * corner UVs are emitted independently, and standalone face-less edges are
 * emitted as OBJ line primitives. Henka-only IDs, material regions, hard-edge
 * flags, seams, and smoothing metadata remain HAMS-only state. The destination
 * is replaced atomically after the complete bounded export is written. */
henka_result henka_authoring_mesh_save_obj(const henka_authoring_mesh* mesh, const char* path);
/* Atomic binary exports in local coordinates. PLY retains indexed polygons,
 * UV lists, regions and edge flags. STL exports facets only, rejects loose
 * edges and triangulates supported polygons in temporary storage. */
henka_result henka_authoring_mesh_save_ply(const henka_authoring_mesh* mesh, const char* path);
/* Uncompressed true color TGA, top row first, straight RGBA input. */
henka_result henka_authoring_save_tga(const char* path,const unsigned char* rgba,
    size_t bytes,uint16_t width,uint16_t height);
henka_result henka_authoring_mesh_save_stl(const henka_authoring_mesh* mesh, const char* path);
henka_result henka_authoring_mesh_load_file(henka_authoring_mesh* mesh, const char* path);
/* Creates a bounded source from a versioned file after validating the file's
 * declared capacities. The output slot must be empty and is assigned only on
 * successful parse and topology validation. */
henka_result henka_authoring_mesh_load_file_new(const char* path, henka_authoring_mesh** out_mesh);

#endif
