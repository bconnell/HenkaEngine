#ifndef HENKA_AUTHORING_MODIFIERS_H
#define HENKA_AUTHORING_MODIFIERS_H

#include <henka/authoring_mesh.h>
#include <henka/persistence.h>

#define HENKA_AUTHORING_MAX_MODIFIERS 16U
/* Serialized count width. Actual admission uses the mesh descriptor and live counts. */
#define HENKA_AUTHORING_MAX_ARRAY_COPIES UINT32_MAX

typedef enum henka_authoring_modifier_type
{
    HENKA_AUTHORING_MODIFIER_MIRROR=0,
    HENKA_AUTHORING_MODIFIER_ARRAY,
    HENKA_AUTHORING_MODIFIER_SHEAR,
    HENKA_AUTHORING_MODIFIER_TAPER,
    HENKA_AUTHORING_MODIFIER_TWIST,
    HENKA_AUTHORING_MODIFIER_BEND,
    HENKA_AUTHORING_MODIFIER_TRIANGULATE,
    HENKA_AUTHORING_MODIFIER_SUBDIVISION,
    HENKA_AUTHORING_MODIFIER_SOLIDIFY,
    HENKA_AUTHORING_MODIFIER_BOOLEAN_UNION,
    HENKA_AUTHORING_MODIFIER_BOOLEAN_DIFFERENCE,
    HENKA_AUTHORING_MODIFIER_BOOLEAN_INTERSECTION,
    HENKA_AUTHORING_MODIFIER_LOOP,
    HENKA_AUTHORING_MODIFIER_RELAX,
    HENKA_AUTHORING_MODIFIER_REFINE, /* Split triangle edges longer than amount once. */
    HENKA_AUTHORING_MODIFIER_RETRIANGULATE, /* Minimum triangle quality gain, 0..1. */
    HENKA_AUTHORING_MODIFIER_RECOVER_QUADS, /* Minimum shared diagonal / mean perimeter edge. */
    HENKA_AUTHORING_MODIFIER_CURVED_RETOPOLOGY, /* Maximum local-space displacement. */
    HENKA_AUTHORING_MODIFIER_SIMPLIFY, /* Explicit triangle target and protected displacement budgets. */
    HENKA_AUTHORING_MODIFIER_COUNT
} henka_authoring_modifier_type;

static inline bool henka_authoring_modifier_is_boolean(henka_authoring_modifier_type type)
{
    return type >= HENKA_AUTHORING_MODIFIER_BOOLEAN_UNION &&
        type <= HENKA_AUTHORING_MODIFIER_BOOLEAN_INTERSECTION;
}

static inline bool henka_authoring_modifier_uses_smoothing(henka_authoring_modifier_type type)
{
    return type == HENKA_AUTHORING_MODIFIER_SUBDIVISION ||
        type == HENKA_AUTHORING_MODIFIER_LOOP || type == HENKA_AUTHORING_MODIFIER_RELAX;
}

typedef enum henka_authoring_modifier_axis
{
    HENKA_AUTHORING_MODIFIER_X=0,
    HENKA_AUTHORING_MODIFIER_Y,
    HENKA_AUTHORING_MODIFIER_Z
} henka_authoring_modifier_axis;

typedef struct henka_authoring_modifier
{
    henka_authoring_modifier_type type;
    henka_authoring_modifier_axis axis;
    bool enabled;
    /* Mirror weld shares vertices exactly on the plane at origin[axis].
     * A welded source must lie entirely on one side of that plane. */
    bool weld;
    henka_vec3 origin;
    /* Array count includes the original, with a nonzero local offset.
     * Simplify: copies is the requested triangle count; offset.x/y are
     * maximum position/UV mapping displacements, offset.z is the minimum
     * local normal dot. The recipe rejects an unattainable target. */
    henka_vec3 offset;
    size_t copies;
    /* Shear/taper factors per axial unit; twist/bend radians per unit.
     * Bend and shear use the next cyclic coordinate as the bend/shear
     * direction. Nonlinear results must be triangles or planar, strictly convex polygons.
     * Subdivision: one Catmull-Clark level, smoothing [0,1].
     * Loop: one triangular refinement level, smoothing [0,1].
     * Relax: one simultaneous neighbor blend [0,1] on triangle meshes,
     * pinning boundaries, hard edges and explicit seams.
     * Solidify: positive thickness of a coplanar open manifold sheet.
     * Triangulate ignores amount. */
    float amount;
    /* Orthogonal CSG: origin is the box center, offset its positive half
     * extents. The source must be a closed rectangular-face solid. */
    uint32_t cut_material_region;
} henka_authoring_modifier;

typedef struct henka_authoring_modifier_report
{
    size_t applied;
    henka_authoring_mesh_counts source;
    henka_authoring_mesh_counts evaluated;
} henka_authoring_modifier_report;

/* An editable, ordered recipe is distinct from a baked source mesh.
 * Persisted recipes do not automatically modify the source on load. */
typedef struct henka_authoring_modifier_recipe
{
    size_t count;
    henka_authoring_modifier items[HENKA_AUTHORING_MAX_MODIFIERS];
} henka_authoring_modifier_recipe;

bool henka_authoring_modifier_recipe_validate(const henka_authoring_modifier_recipe* recipe);
/* Ordered recipe mutations validate a private copy before publication.
 * Insertion accepts index == count; move uses final-list indices.
 * Replacing an item also supports enable/disable without a second authority. */
henka_result henka_authoring_modifier_recipe_insert(
    henka_authoring_modifier_recipe* recipe,size_t index,const henka_authoring_modifier* item);
henka_result henka_authoring_modifier_recipe_replace(
    henka_authoring_modifier_recipe* recipe,size_t index,const henka_authoring_modifier* item);
henka_result henka_authoring_modifier_recipe_remove(
    henka_authoring_modifier_recipe* recipe,size_t index);
henka_result henka_authoring_modifier_recipe_move(
    henka_authoring_modifier_recipe* recipe,size_t from,size_t to);
/* Writes exact binary32 fields encoded as canonical hexadecimal records
 * into a caller-owned candidate settings map. The enclosing owner performs
 * atomic file publication. Reading publishes only a fully validated recipe.
 * Prefix uses the owning asset's existing settings namespace. */
henka_result henka_authoring_modifier_recipe_write_settings(
    const henka_authoring_modifier_recipe* recipe,henka_settings* settings,const char* prefix);
henka_result henka_authoring_modifier_recipe_read_settings(
    const henka_settings* settings,const char* prefix,henka_authoring_modifier_recipe* out_recipe);

/* Ordered non-destructive evaluation. The output retains source lineage
 * and untouched component IDs. Boolean rebuilds all component identities;
 * subdivision replaces edge/face identities;
 * new components receive fresh IDs. No source
 * mutation or history publication occurs on success or failure. Disabled
 * entries are skipped. Descriptors/array counts and mesh capacities bound
 * all work; the caller owns the output on success only. */
henka_result henka_authoring_modifier_stack_evaluate(
    const henka_authoring_mesh* source,const henka_authoring_modifier* modifiers,
    size_t count,henka_authoring_mesh** out_mesh,henka_authoring_modifier_report* out_report);

/* One planar, curved or quad recovery pass on unique source face IDs.
 * Both triangles must be selected. out_flips counts flipped or merged pairs.
 * The caller owns the evaluated clone, including
 * when no pair qualifies. Selection is transient and never enters a recipe. */
henka_result henka_authoring_retopology_region_evaluate(
    const henka_authoring_mesh* source,const henka_authoring_modifier* operation,
    const henka_authoring_face_id* faces,size_t face_count,
    henka_authoring_mesh** out_mesh,size_t* out_flips);

#endif
