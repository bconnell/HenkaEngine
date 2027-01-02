#ifndef HENKA_AUTHORING_MESH_INTERNAL_H
#define HENKA_AUTHORING_MESH_INTERNAL_H

#include <henka/authoring_mesh.h>

typedef struct henka_authoring_face_loop_update
{
    henka_authoring_face_id face_id;
    bool remove;
    const henka_authoring_vertex_id* vertices;
    const henka_vec2* uvs;
    size_t corner_count;
    uint32_t material_region;
    bool smooth;
} henka_authoring_face_loop_update;

/* Replaces selected face loops on a candidate mesh while preserving face IDs
 * and reconciling the complete active edge relation. All update storage is
 * borrowed for the duration of the call and remains caller-owned. */
henka_result henka_authoring_mesh_apply_face_loop_updates_internal(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_loop_update* updates,
    size_t update_count);

/* Removes a set of distinct unreferenced vertices from a private candidate
 * after validating the entire set and all face/edge references. A single
 * graph scan avoids repeating the orphan check for every collapse. */
henka_result henka_authoring_mesh_remove_unreferenced_vertices_internal(
    henka_authoring_mesh* mesh,const henka_authoring_vertex_id* ids,size_t count);

/* Reverses one face's corner winding on a candidate mesh. The undirected
 * edge relation is unchanged, so existing edge IDs and adjacency stay valid. */
henka_result henka_authoring_mesh_reverse_face_winding_internal(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id);

/* Ear clipping on a validated source polygon with more than three corners.
 * On success the caller owns corner_count - 2 triples in each array. */
henka_result henka_authoring_face_triangles_internal(
    const henka_authoring_mesh* mesh, const henka_authoring_face* source,
    henka_authoring_vertex_id (**out_vertices)[3], henka_vec2 (**out_uvs)[3]);

/* Winding-oriented double-precision polygon normal for geometric operations. */
bool henka_authoring_mesh_face_normal_area_internal(
    const henka_authoring_mesh* mesh, const henka_authoring_face* face, double out[3]);

henka_result henka_authoring_mesh_recover_quads_internal(
    henka_authoring_mesh* mesh,
    float minimum_normal_dot,
    float minimum_diagonal_ratio,
    float uv_epsilon,
    const henka_authoring_face_id* region, size_t region_count,
    size_t* out_merged_pairs);

/* Transport the authoritative source edge UVs to the generated wall strip
 * [first, second, offset-second, offset-first]. Use its physical edge
 * lengths and shear, retain source-edge texel scale, and use a metre chart
 * only for a coincident source UV pair. Failed representation writes no UVs. */
henka_result henka_authoring_mesh_wall_uvs_internal(
    const henka_authoring_mesh* mesh,const henka_authoring_vertex_id ids[4],
    henka_vec2 first_uv,henka_vec2 second_uv,henka_vec2 out[4]);

#endif
