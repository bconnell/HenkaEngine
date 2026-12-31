#ifndef HENKA_MESH_H
#define HENKA_MESH_H

#include <henka/math.h>
#include <henka/result.h>
#include <henka/terrain_mesh.h>

typedef struct henka_engine henka_engine;
typedef struct henka_mesh henka_mesh;
typedef struct henka_authoring_mesh henka_authoring_mesh;
typedef struct henka_model_data henka_model_data;
typedef struct henka_model_vertex henka_model_vertex;
typedef struct henka_mesh_stream henka_mesh_stream;

/* Mesh creation requires an initialized empty output slot and assigns it only
 * after a successful upload. A non-empty slot is rejected and preserved. */
henka_result henka_mesh_create_cube(henka_engine* engine, henka_mesh** out_mesh);
henka_result henka_mesh_create_uv_sphere(
    henka_engine* engine,
    float radius,
    int segments,
    int rings,
    henka_mesh** out_mesh);
/* Procedural mesh inputs must be finite and remain within documented safe limits. */
henka_result henka_mesh_create_plane(henka_engine* engine, float width, float depth, henka_mesh** out_mesh);
henka_result henka_mesh_create_debug_grid(henka_engine* engine, int half_extent, float spacing, henka_mesh** out_mesh);
henka_result henka_mesh_create_line(henka_engine* engine, henka_vec3 start, henka_vec3 end, henka_mesh** out_mesh);
henka_result henka_mesh_create_circle_ring(henka_engine* engine, float radius, int segments, henka_mesh** out_mesh);
henka_result henka_mesh_create_from_model_data(henka_engine* engine, const henka_model_data* model, henka_mesh** out_mesh);
/* Evaluates bounded editor-owned polygon data and uploads a transactional
 * render mesh. Face-backed sources use triangles; homogeneous wire-only and
 * isolated-vertex sources use lines and points respectively. Mixed sources
 * use bounded composite ownership for triangle, line, and point parts without
 * dropping a valid source component. The source remains caller-owned and is
 * never mutated. The output slot must be NULL and is assigned only after a
 * successful upload. */
henka_result henka_mesh_create_from_authoring_mesh(
    henka_engine* engine,
    const henka_authoring_mesh* source,
    henka_mesh** out_mesh);
henka_result henka_mesh_create_from_obj(henka_engine* engine, const char* path, henka_mesh** out_mesh);
henka_result henka_mesh_create_from_gltf(henka_engine* engine, const char* path, henka_mesh** out_mesh);
/* Creates a graphical mesh from one render-resident Terrain chunk. */
henka_result henka_mesh_create_from_terrain_chunk(
    henka_engine* engine,
    const henka_terrain_world* world,
    henka_terrain_chunk_id chunk_id,
    uint32_t lod_level,
    henka_mesh** out_mesh,
    henka_terrain_revision* out_revision,
    henka_terrain_generation* out_generation);
henka_result henka_mesh_create_from_terrain_chunk_with_edge_mask(
    henka_engine* engine,
    const henka_terrain_world* world,
    henka_terrain_chunk_id chunk_id,
    uint32_t lod_level,
    uint32_t edge_transition_mask,
    uint32_t fallback_skirt_mask,
    henka_mesh** out_mesh,
    henka_terrain_revision* out_revision,
    henka_terrain_generation* out_generation);
/* Returns the bounded material-region range carried by the uploaded mesh.
 * Region values are metadata only until shared multi-material submesh binding
 * is implemented; the range remains useful for authoring diagnostics. */
henka_result henka_mesh_get_material_region_range(
    const henka_mesh* mesh,
    uint32_t* out_min_region,
    uint32_t* out_max_region);
/* Application-owned double-buffered triangle stream for fixed-tick particles,
 * trails and other live geometry. Capacity is caller-chosen and checked
 * against native draw/allocation limits. No per-submit GPU allocations.
 * Supply finite orthonormal explicit normals/tangents and RGBA; source bytes are copied.
 * Invalid or failed upload leaves the previous published mesh untouched.
 * A zero/zero submission publishes no drawable mesh. The returned mesh is
 * borrowed until the next successful submission; attach the current mesh to
 * the scene after each success, and detach before destroying the stream. */
henka_result henka_mesh_stream_create(henka_engine* engine,
    size_t vertex_capacity, size_t index_capacity, henka_mesh_stream** out_stream);
henka_result henka_mesh_stream_submit(henka_mesh_stream* stream,
    const henka_model_vertex* vertices, size_t vertex_count,
    const uint32_t* indices, size_t index_count);
henka_mesh* henka_mesh_stream_get_mesh(const henka_mesh_stream* stream);
void henka_mesh_stream_destroy(henka_mesh_stream* stream);
/* Releases caller-owned meshes. Manager- or stream-owned borrowed meshes are ignored. */
void henka_mesh_destroy(henka_mesh* mesh);

#endif
