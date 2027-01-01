#ifndef HENKA_AUTHORING_SIMPLIFY_H
#define HENKA_AUTHORING_SIMPLIFY_H

#include <henka/authoring_mesh.h>

/* Explicit caller budgets. Endpoint-only contraction retains the positions
 * and attributes of surviving vertices; the bounds are conservative mapping
 * displacement bounds, not a claim of a globally intersection-free surface.
 * Boundary, material, flat/hard and UV chart vertices remain pinned. */
typedef struct henka_authoring_simplify_options
{
    size_t target_triangles;
    double max_position_displacement;
    double max_uv_displacement;
    double minimum_normal_dot;
} henka_authoring_simplify_options;

typedef struct henka_authoring_simplify_report
{
    size_t source_triangles;
    size_t result_triangles;
    size_t collapsed_edges;
    size_t passes;
    double maximum_position_displacement;
    double maximum_uv_displacement;
    bool target_reached;
} henka_authoring_simplify_report;

/* Non-destructive authoring candidate. Source must be consistently wound
 * manifold triangles with no loose components; out_mesh must be NULL on
 * entry. The result can stop above target when constraints prohibit further
 * contractions. Success reports that explicitly; failure does not publish
 * an output mesh or change the source. Source lineage and untouched IDs are
 * retained, removed vertices/faces are never reused. No implicit LOD swap. */
henka_result henka_authoring_mesh_simplify(
    const henka_authoring_mesh* source,
    const henka_authoring_simplify_options* options,
    henka_authoring_mesh** out_mesh,
    henka_authoring_simplify_report* out_report);

#endif
