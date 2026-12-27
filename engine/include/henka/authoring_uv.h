#ifndef HENKA_AUTHORING_UV_H
#define HENKA_AUTHORING_UV_H

#include <stdbool.h>

#include <henka/authoring_mesh.h>

typedef enum henka_authoring_uv_projection_axis
{
    HENKA_AUTHORING_UV_PROJECT_X = 0,
    HENKA_AUTHORING_UV_PROJECT_Y,
    HENKA_AUTHORING_UV_PROJECT_Z
} henka_authoring_uv_projection_axis;

henka_result henka_authoring_mesh_project_face_uv(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    henka_authoring_uv_projection_axis axis);
henka_result henka_authoring_mesh_transform_face_uv(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    henka_vec2 scale,
    henka_vec2 offset);
henka_result henka_authoring_mesh_pack_face_uv(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    float padding);
/* Applies one bounded UV transform to the complete topological island that
 * contains seed_face_id.  Faces are connected only across edges whose
 * per-corner UVs do not form a seam.  The candidate is published atomically. */
henka_result henka_authoring_mesh_transform_uv_island(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id seed_face_id,
    henka_vec2 scale,
    henka_vec2 offset);
/* Packs the complete UV island that contains seed_face_id into the unit square
 * with the requested uniform padding.  Existing seams remain boundaries and
 * the operation is transactional. */
henka_result henka_authoring_mesh_pack_uv_island(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id seed_face_id,
    float padding);
/* Packs every topological UV island into a deterministic bounded grid inside
 * the unit square.  Existing per-island UV proportions and explicit seam
 * boundaries are preserved, and the candidate is published atomically. */
henka_result henka_authoring_mesh_pack_uv_islands(
    henka_authoring_mesh* mesh,
    float padding);
/* Projects each connected planar UV island on a deterministic dominant-axis
 * chart, then packs the charts into the unit square.  Explicit seam
 * boundaries remain intact; non-planar or degenerate input is rejected
 * without changing the source mesh. */
henka_result henka_authoring_mesh_unwrap_planar_faces(
    henka_authoring_mesh* mesh,
    float padding);
/* Unwraps the complete mesh with a bounded cylindrical chart around axis.
 * The angular coordinate is normalized to U, the axial coordinate to V, and
 * the generated wrap boundary is marked as a UV seam.  The candidate is
 * published atomically; degenerate radial or axial input is rejected. */
henka_result henka_authoring_mesh_unwrap_cylindrical_faces(
    henka_authoring_mesh* mesh,
    henka_authoring_uv_projection_axis axis,
    float padding);
/* Unwraps a bounded ellipsoidal/spherical surface around axis using longitude
 * for U and latitude for V.  Pole vertices receive a stable centered U value,
 * and the generated longitude wrap boundary is marked as a UV seam.  The
 * candidate is published atomically; degenerate bounds are rejected. */
henka_result henka_authoring_mesh_unwrap_spherical_faces(
    henka_authoring_mesh* mesh,
    henka_authoring_uv_projection_axis axis,
    float padding);
typedef struct henka_authoring_uv_atlas_report
{
    size_t chart_count;
    size_t added_seams;
    double atlas_scale;
} henka_authoring_uv_atlas_report;

/* Automatic convex surface charts. Compatible coplanar neighbors share
 * one orthonormal chart if their projected interiors do not overlap.
 * Other faces form separate charts. A common atlas scale preserves
 * relative projected texel density. Padding is absolute in (0,0.5).
 * Concave/degenerate polygons or insufficient budget fail transactionally. */
henka_result henka_authoring_mesh_unwrap_auto(
    henka_authoring_mesh* mesh,float padding,henka_authoring_uv_atlas_report* out_report);
/* Read finite face or seam-connected island bounds without changing the mesh.
 * Distinct output locations are required and written only on success. */
henka_result henka_authoring_mesh_get_uv_bounds(
    const henka_authoring_mesh* mesh, henka_authoring_face_id seed_face_id,
    bool whole_island, henka_vec2* out_minimum, henka_vec2* out_maximum);
/* Applies scale, then rotation (radians), about pivot, then translation.
 * For an island, the original seam-connected membership is captured before
 * editing. Non-finite inputs, out-of-range results, newly collapsed UV
 * edges and loss or unexpected reversal of nonzero corner turns fail atomically. */
henka_result henka_authoring_mesh_affine_uv(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id seed_face_id,
    bool whole_island,
    henka_vec2 scale,
    float radians,
    henka_vec2 pivot,
    henka_vec2 translation);
typedef struct henka_authoring_uv_harmonic_report
{
    size_t faces;
    size_t chart_vertices;
    size_t boundary_vertices;
    size_t iterations;
} henka_authoring_uv_harmonic_report;
/* Unwrap the seam/hard/material-bounded triangular disk containing seed.
 * Arclength boundary circle and uniform positive graph weights. Requires
 * one boundary loop and converged, nonoverlapping positive-winding UVs.
 * Other charts are untouched; subsequent packing is explicit. */
henka_result henka_authoring_mesh_unwrap_harmonic(
    henka_authoring_mesh* mesh,henka_authoring_face_id seed,float padding,
    henka_authoring_uv_harmonic_report* out_report);
/* Move one face corner, or both endpoints of its outgoing edge. Welded
 * movement follows UV-continuous incident edges; split moves only the seed
 * corner(s) and marks their affected shared edges as explicit seams.
 * Coordinates may leave the unit tile. No geometric topology is changed. */
henka_result henka_authoring_mesh_move_uv_component(
    henka_authoring_mesh* mesh,henka_authoring_face_id face_id,size_t corner,
    bool edge,bool split,henka_vec2 offset,size_t* out_moved);
bool henka_authoring_mesh_face_uvs_are_finite(
    const henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id);
bool henka_authoring_mesh_faces_share_uv_seam(
    const henka_authoring_mesh* mesh,
    henka_authoring_face_id first_face_id,
    henka_authoring_face_id second_face_id);

#endif
