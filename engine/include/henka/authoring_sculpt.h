#ifndef HENKA_AUTHORING_SCULPT_H
#define HENKA_AUTHORING_SCULPT_H

#include <henka/authoring_mesh.h>

/* Legacy batch size for source compatibility. Admission depends on live topology. */
#define HENKA_AUTHORING_SCULPT_MAX_DABS 64U

/* Viewport work allowance per frame. This does not limit offline strokes. */
size_t henka_authoring_mesh_sculpt_capacity(const henka_authoring_mesh* mesh);

typedef enum henka_authoring_sculpt_mode
{
    HENKA_AUTHORING_SCULPT_INFLATE = 0,
    HENKA_AUTHORING_SCULPT_SMOOTH,
    HENKA_AUTHORING_SCULPT_FLATTEN,
    HENKA_AUTHORING_SCULPT_GRAB,
    HENKA_AUTHORING_SCULPT_PINCH,
    HENKA_AUTHORING_SCULPT_SPREAD,
    HENKA_AUTHORING_SCULPT_TWIST,
    HENKA_AUTHORING_SCULPT_TRIM,
    HENKA_AUTHORING_SCULPT_RELAX,
    HENKA_AUTHORING_SCULPT_POLISH,
    HENKA_AUTHORING_SCULPT_CREASE,
    HENKA_AUTHORING_SCULPT_RIDGE
} henka_authoring_sculpt_mode;

typedef struct henka_authoring_sculpt_dab
{
    henka_authoring_sculpt_mode mode;
    henka_vec3 center;
    float radius;
    /* Inflate: signed local distance. Other modes: blend in [0,1].
     * Twist uses a fraction of a quarter turn. Crease and Ridge pinch
     * tangentially and displace along the normal by up to radius/4.
     * Relax uses tangential smoothing, Polish uses normal smoothing. */
    float strength;
    /* Flatten and Trim: plane normal (Trim affects only the positive side).
     * Twist: right-hand axis. Grab: local displacement vector. */
    henka_vec3 direction;
    bool preserve_features;
} henka_authoring_sculpt_dab;

typedef struct henka_authoring_sculpt_report
{
    size_t changed_vertices;
    size_t applied_dabs;
} henka_authoring_sculpt_report;

/* Evaluate an ordered stroke on a polygonal authoring surface. The caller
 * supplies dab_count valid entries. Work scales with path length and topology.
 * Interactive callers should schedule input with the frame allowance.
 * Each dab uses a simultaneous immutable-position snapshot and a compact
 * radial falloff. Hard/seamed/boundary edges may be protected. All dabs
 * succeed together or the source is unchanged. Triangle collapse and
 * winding reversal are rejected; global surface intersection is not certified.
 * Logical IDs, topology, corner UVs and material metadata are unchanged. */
henka_result henka_authoring_mesh_sculpt_stroke(
    henka_authoring_mesh* mesh,
    const henka_authoring_sculpt_dab* dabs,
    size_t dab_count,
    henka_authoring_sculpt_report* out_report);

/* Explicit local reflection planes through the mesh origin. The default
 * zero mask preserves the ordinary stroke. A dab is applied once to each
 * affected vertex through the nearest reflected brush; exact ties blend
 * displacements so seam/coincident brushes never double-apply. */
#define HENKA_AUTHORING_SCULPT_SYMMETRY_X (UINT32_C(1) << 0U)
#define HENKA_AUTHORING_SCULPT_SYMMETRY_Y (UINT32_C(1) << 1U)
#define HENKA_AUTHORING_SCULPT_SYMMETRY_Z (UINT32_C(1) << 2U)

/* Same existing scheduling allowance with reflected vertex work included.
 * This never limits an offline ordered stroke. */
size_t henka_authoring_mesh_sculpt_capacity_with_symmetry(
    const henka_authoring_mesh* mesh, uint32_t symmetry_axes);

henka_result henka_authoring_mesh_sculpt_stroke_with_symmetry(
    henka_authoring_mesh* mesh,
    const henka_authoring_sculpt_dab* dabs,
    size_t dab_count,
    uint32_t symmetry_axes,
    henka_authoring_sculpt_report* out_report);

#endif
