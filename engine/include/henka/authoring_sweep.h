#ifndef HENKA_AUTHORING_SWEEP_H
#define HENKA_AUTHORING_SWEEP_H

#include <henka/authoring_mesh.h>

/* Exact minimum native topology capacities and conservative profile edge-pair
 * admission budget. Output descriptors are zeroed on failure. No allocation. */
henka_result henka_authoring_profile_sweep_requirements(
    size_t profile_count, size_t path_count, bool capped,
    henka_authoring_mesh_desc* out, size_t* out_pair_budget);

/* Sweeps one caller-authored simple closed XY profile along an open polyline
 * in object-local coordinates. Neither contour endpoint is repeated. Either
 * profile winding is accepted. The initial_up vector establishes profile +Y
 * projected onto the first tangent's perpendicular plane; it must not be
 * parallel to the first path segment. Corner rings use the normalized tangent
 * bisector and minimal-rotation transport of the preceding frame.
 *
 * Side quads share native vertices and have independent corner UVs based on
 * profile and path arc length. Optional end caps are native polygons with
 * separate aspect-preserving planar UVs and hard boundary edges.
 *
 * This slice rejects invalid profiles, zero/reversing spans, locally folded
 * or collapsed stored faces, exhausted resource/work capacity, and failed
 * allocations. It does not solve global self-intersection between distant
 * spans, closed trajectories, or variable profiles. Inputs are borrowed.
 * On failure, the output is NULL and no candidate ownership transfers. */
henka_result henka_authoring_mesh_create_profile_sweep(
    const henka_authoring_mesh_desc* desc, const henka_vec2* profile,
    size_t profile_count, const henka_vec3* path, size_t path_count,
    henka_vec3 initial_up, bool capped, bool smooth_sides,
    size_t validation_pair_budget, henka_authoring_mesh** out_mesh);

#endif
